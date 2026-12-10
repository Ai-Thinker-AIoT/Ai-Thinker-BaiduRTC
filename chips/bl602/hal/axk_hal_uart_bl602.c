/**
 * @file      axk_hal_uart_bl602.c
 * @brief     BL602 串口 HAL 实现（VB6824 语音通道）
 * @author    Master-Yang
 * @date      2026-08-24
 * @version   1.0.0
 *
 * 实现 app/hal/api/axk_hal_uart.h 契约，并保持预编译库所需的
 * ABI 符号（uart_send_data / uart_ota_send_data / uart_set_baudrate）。
 *
 * 说明：
 * - 当前实现只支持一个串口实例（VB6824 通道），端口号在 init 时由 cfg 指定，
 *   其余端口调用返回错误。
 * - DMA 门控 / OTA flush 等 BL602 特化调优保留在本文件内部，不暴露到契约接口；
 *   命令 TX 锁与 RX 活动查询已提升为通用 HAL 契约（axk_hal_uart_*）。
 * - RX 以字节流回调交付（中断上下文），帧解析归消费者。
 */

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include <FreeRTOS.h>
#include <task.h>
#include <semphr.h>

#include <hosal_uart.h>
#include <bl602_uart.h>
#include <uart_reg.h>

#include "axk_hal_uart.h"

/* 预编译库 ABI 环形缓冲（由应用层环形缓冲模块提供） */
extern int32_t aiio_ring_buff_flush(void *ring_buff);
extern void *at_ring_buff_s;

/* 音频使能标志（ABI：预编译库引用，勿改名） */
bool audio_enable = true;

/* 串口设备实例：由 cfg 初始化 */
static hosal_uart_dev_t s_axk_uart_dev;

/* 已配置端口号（仅支持一个实例） */
static uint8_t s_uart_port = 0xFF;

/* RX 回调（中断上下文调用，禁止阻塞） */
static axk_hal_uart_rx_cb_t s_rx_cb = NULL;
static void *s_rx_arg = NULL;
static axk_hal_uart_rx_observer_t s_rx_observer = NULL;
static void *s_rx_observer_arg = NULL;

int axk_hal_uart_set_rx_observer(axk_hal_uart_rx_observer_t cb, void *arg)
{
    s_rx_observer = cb;
    s_rx_observer_arg = arg;
    return 0;
}

int axk_hal_uart_get_rx_observer(axk_hal_uart_rx_observer_t *cb, void **arg)
{
    if (cb != NULL) {
        *cb = s_rx_observer;
    }
    if (arg != NULL) {
        *arg = s_rx_observer_arg;
    }
    return 0;
}

/* TX 互斥：串行化所有发送（音频 DMA 与 OTA polling 不重叠） */
static SemaphoreHandle_t s_uart_tx_mutex = NULL;

/* DMA 门控：boot 时 false → 发送走 polling（OTA 安全）；
 * WiFi 连接后由 axk_uart_dma_tx_enable(true) 开启，音频走 DMA */
static bool s_dma_tx_enabled = false;

/* DMA TX 完成标志（ISR 置位，发送方忙等轮询） */
static volatile int s_dma_tx_done = 0;

/* 跟踪硬件 txFifoDmaEnable 状态，避免重复寄存器写干扰并发 RX */
static bool s_dma_tx_fifo_active = false;

/* 最近一次 RX 字节到达时刻（ISR 更新，供工厂模式能量流停止检测） */
static volatile uint32_t s_last_uart_rx_tick = 0;

/**
 * @brief 以 polling 方式发送（调用方须已持有互斥锁）。
 */
static void uart_send_polling_nolock(const uint8_t *data, uint16_t len)
{
    hosal_uart_send(&s_axk_uart_dev, (char *)data, len);
}

/**
 * @brief 显式关闭 TX FIFO DMA（OTA polling / 波特率切换前必须调用）。
 */
static void uart_dma_tx_flush(void)
{
    if (s_dma_tx_fifo_active) {
        UART_FifoCfg_Type fifoCfg = {
            .txFifoDmaThreshold = 0x10,
            .rxFifoDmaThreshold = 0x10,
            .txFifoDmaEnable = DISABLE,
            .rxFifoDmaEnable = DISABLE,
        };
        UART_FifoConfig(s_axk_uart_dev.port, &fifoCfg);
        s_dma_tx_fifo_active = false;
    }
}

/**
 * @brief DMA TX 完成回调（中断上下文）：置位完成标志。
 */
static int uart_tx_dma_callback(void *p_arg)
{
    (void)p_arg;
    s_dma_tx_done = 1;
    return 0;
}

/**
 * @brief UART RX 中断回调：读取 FIFO 并以字节流交付注册的回调。
 */
static int uart_rx_callback(void *p_arg)
{
    uint8_t data_buf[32];
    int ret;

    (void)p_arg;
    ret = hosal_uart_receive(&s_axk_uart_dev, data_buf, sizeof(data_buf));
    if (ret > 0) {
        s_last_uart_rx_tick = (uint32_t)xTaskGetTickCountFromISR();
        if (s_rx_cb != NULL) {
            s_rx_cb(s_uart_port, data_buf, (uint16_t)ret, s_rx_arg);
        }
        if (s_rx_observer != NULL) {
            s_rx_observer(s_uart_port, data_buf, (uint16_t)ret, s_rx_observer_arg);
        }
    }
    return 0;
}

/**
 * @brief 获取最近一次 RX 字节到达时刻（HAL 契约，工厂模式退出确认用）。
 */
uint32_t axk_hal_uart_get_last_rx_tick(void)
{
    return s_last_uart_rx_tick;
}

/**
 * @brief 初始化串口（HAL 契约）。
 */
int axk_hal_uart_init(const axk_hal_uart_cfg_t *cfg,
                      axk_hal_uart_rx_cb_t cb, void *arg)
{
    if (cfg == NULL || cb == NULL) {
        return -1;
    }

    s_uart_port = cfg->port;
    s_rx_cb = cb;
    s_rx_arg = arg;

    s_axk_uart_dev.config.uart_id = cfg->port;
    s_axk_uart_dev.config.tx_pin = cfg->tx_pin;
    s_axk_uart_dev.config.rx_pin = cfg->rx_pin;
    s_axk_uart_dev.config.cts_pin = cfg->cts_pin;
    s_axk_uart_dev.config.rts_pin = cfg->rts_pin;
    s_axk_uart_dev.config.baud_rate = cfg->baudrate;
    s_axk_uart_dev.config.data_width = HOSAL_DATA_WIDTH_8BIT;
    s_axk_uart_dev.config.parity = HOSAL_NO_PARITY;
    s_axk_uart_dev.config.stop_bits = HOSAL_STOP_BITS_1;
    s_axk_uart_dev.config.mode = HOSAL_UART_MODE_POLL;

    if (s_uart_tx_mutex == NULL) {
        s_uart_tx_mutex = xSemaphoreCreateMutex();
    }

    hosal_uart_init(&s_axk_uart_dev);
    hosal_uart_callback_set(&s_axk_uart_dev, HOSAL_UART_TX_DMA_CALLBACK,
                            uart_tx_dma_callback, NULL);
    return 0;
}

/**
 * @brief 使能串口 RX（HAL 契约）。
 *
 * 先注册 RX 回调、后开启中断模式，避免"中断已开但回调未挂"的窗口。
 * 调用方须在读取任务等消费端就绪后调用（见 app_main 启动顺序）。
 */
int axk_hal_uart_rx_enable(void)
{
    if (s_uart_port == 0xFF) {
        return -1;
    }
    hosal_uart_callback_set(&s_axk_uart_dev, HOSAL_UART_RX_CALLBACK,
                            uart_rx_callback, NULL);
    hosal_uart_ioctl(&s_axk_uart_dev, HOSAL_UART_MODE_SET,
                     (void *)HOSAL_UART_MODE_INT);
    return 0;
}

/**
 * @brief 发送数据（HAL 契约）。
 *
 * DMA 门控开启时走 DMA TX（音频热路径），未开启走 polling（OTA 安全）。
 */
int axk_hal_uart_send(uint8_t port, const uint8_t *data, uint16_t len)
{
    if (port != s_uart_port || data == NULL || len == 0) {
        return -1;
    }

    xSemaphoreTake(s_uart_tx_mutex, portMAX_DELAY);

    /* DMA 门控关闭：polling 发送（与 OTA polling 永不共存 FIFO DMA） */
    if (!s_dma_tx_enabled) {
        uart_send_polling_nolock(data, len);
        xSemaphoreGive(s_uart_tx_mutex);
        return 0;
    }

    /* 每轮 burst 只使能一次 TX FIFO DMA，减少寄存器写次数（避免干扰并发 RX） */
    if (!s_dma_tx_fifo_active) {
        UART_FifoCfg_Type fifoCfg = {
            .txFifoDmaThreshold = 0x10,
            .rxFifoDmaThreshold = 0x10,
            .txFifoDmaEnable = ENABLE,
            .rxFifoDmaEnable = DISABLE,
        };
        UART_FifoConfig(s_axk_uart_dev.port, &fifoCfg);
        s_dma_tx_fifo_active = true;
    }

    hosal_uart_dma_cfg_t dma_cfg;
    dma_cfg.dma_buf = (uint8_t *)data;
    dma_cfg.dma_buf_size = len;

    s_dma_tx_done = 0;
    int ret = hosal_uart_ioctl(&s_axk_uart_dev, HOSAL_UART_DMA_TX_START,
                               &dma_cfg);
    if (ret != 0) {
        uart_send_polling_nolock(data, len);
        goto cleanup;
    }

    /* 忙等 DMA 完成（322B @ 2Mbps ≈ 1.6ms，超时 1000 × taskYIELD） */
    uint32_t timeout = 1000;
    while (s_dma_tx_done == 0 && timeout > 0) {
        taskYIELD();
        timeout--;
    }

    if (s_dma_tx_done == 0) {
        if (s_axk_uart_dev.dma_tx_chan >= 0) {
            hosal_dma_chan_stop(s_axk_uart_dev.dma_tx_chan);
        }
        hosal_uart_ioctl(&s_axk_uart_dev, HOSAL_UART_FLUSH, NULL);
        uart_send_polling_nolock(data, len);
    }

cleanup:
    /* TX FIFO DMA 刻意不在此关闭——连续音频帧复用同一使能；
     * 切回 polling 前由 uart_ota_send_data / 波特率切换调用 flush */
    xSemaphoreGive(s_uart_tx_mutex);
    return 0;
}

/**
 * @brief 切换波特率（HAL 契约）。
 */
int axk_hal_uart_set_baudrate(uint8_t port, uint32_t baudrate)
{
    if (port != s_uart_port || baudrate == 0) {
        return -1;
    }
    /* 波特率切换会清 FIFO DMA 配置，使缓存标志失效 */
    s_dma_tx_fifo_active = false;
    hosal_uart_ioctl(&s_axk_uart_dev, HOSAL_UART_BAUD_SET,
                     (void *)(uintptr_t)baudrate);
    return 0;
}

/* ════════════════ ABI 兼容出口（预编译库引用，勿改名） ════════════════ */

/**
 * @brief 音频数据发送（ABI：预编译库调用）。
 */
void uart_send_data(char *data, uint16_t len)
{
    if (!audio_enable || data == NULL || len == 0) {
        return;
    }
    axk_hal_uart_send(s_uart_port, (const uint8_t *)data, len);
}

/**
 * @brief OTA 数据发送（ABI：预编译库调用）。
 *
 * 必须保持 polling：先 flush 残留 TX FIFO DMA，再轮询发送。
 */
void uart_ota_send_data(char *data, uint16_t len)
{
    xSemaphoreTake(s_uart_tx_mutex, portMAX_DELAY);
    uart_dma_tx_flush();
    hosal_uart_send(&s_axk_uart_dev, data, len);
    xSemaphoreGive(s_uart_tx_mutex);
}

/**
 * @brief 设置串口波特率（ABI：预编译库调用）。
 *
 * 切换前刷新环形缓冲（丢弃半帧残留）并失效 DMA 缓存标志。
 */
void uart_set_baudrate(int baudrate)
{
    aiio_ring_buff_flush(at_ring_buff_s);
    axk_hal_uart_set_baudrate(s_uart_port, (uint32_t)baudrate);
}

/* ════════════════ BL602 特化调优控制（应用层事件驱动） ════════════════ */

/**
 * @brief 开启/关闭 DMA TX 门控（WiFi 连接后开启，音频发送改走 DMA）。
 */
void axk_uart_dma_tx_enable(bool enable)
{
    s_dma_tx_enabled = enable;
    if (enable) {
        printf("[UART] DMA TX gate OPEN — audio will use DMA\r\n");
    }
}

/**
 * @brief 冲刷残留 TX FIFO DMA（AT 命令发送前调用）。
 */
void axk_uart_dma_tx_flush(void)
{
    uart_dma_tx_flush();
}

/**
 * @brief 命令发送前锁定（HAL 契约）。
 *
 * flush 残留 DMA；不在此拿互斥锁，避免与 uart_send_data 内的取锁
 * 形成非递归死锁。
 */
void axk_hal_uart_cmd_tx_lock(void)
{
    uart_dma_tx_flush();
}

/**
 * @brief 命令发送后解锁（HAL 契约；空操作，下一音频帧自动重开 DMA）。
 */
void axk_hal_uart_cmd_tx_unlock(void)
{
    /* no-op */
}
