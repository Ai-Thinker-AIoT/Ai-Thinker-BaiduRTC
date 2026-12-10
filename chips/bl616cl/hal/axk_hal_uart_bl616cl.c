/**
 * @file      axk_hal_uart_bl616cl.c
 * @brief     BL616CL 串口 HAL 实现（VB6824 语音通道）。
 * @author    Master-Yang
 * @date      2026-11-02
 * @version   1.1.0
 *
 * 实现 app/hal/api/axk_hal_uart.h 契约，并保持预编译库所需的 ABI 符号
 * （uart_send_data / uart_ota_send_data / uart_set_baudrate）。
 *
 * 说明：
 * - 当前只支持一个串口实例（VB6824 通道），端口号由 init 的 cfg 指定，
 *   其余端口调用返回错误；
 * - 发送采用环形缓冲 + TX FIFO 中断：调用方只入队，整帧原子由互斥锁保证；
 *   队列满时等待发送中断腾出空间，超时上报错误，不静默丢帧；
 * - 接收采用 FIFO 阈值 + RTO 超时双重触发，每次中断批量交付（≤32 字节），
 *   回调运行在中断上下文，禁止阻塞；
 * - DMA 发送门控接口保留（axk_uart_dma_tx_enable），当前不启用 DMA 通道。
 */

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include <FreeRTOS.h>
#include <task.h>
#include <semphr.h>

#include "bflb_core.h"
#include "bflb_clock.h"
#include "bflb_gpio.h"
#include "bflb_irq.h"
#include "bflb_uart.h"
#include "hardware/uart_reg.h"

#include "axk_config.h"
#include "axk_hal_uart.h"
#include "axk_pal/axk_pal_task.h"
#include "axk_ringbuff.h"

/* 单次中断最多取走的字节数（限制单次中断占用时间） */
#define AXK_UART_RX_BATCH_MAX 32

/* FIFO 阈值：达到 8 字节即中断；尾字节由 RTO 超时取走 */
#define AXK_UART_TX_FIFO_TH   7
#define AXK_UART_RX_FIFO_TH   7

/* TX FIFO 深度（数据手册 2.10.5：TX/RX FIFO 各 32 字节） */
#define AXK_UART_TX_FIFO_DEPTH 32

/* 接收超时值：与 SDK 中其它 UART 使用方保持一致 */
#define AXK_UART_RTO_VALUE    0x80

/* 无流控引脚时的占位值（与 axk_hal_uart.h 约定一致） */
#define AXK_UART_PIN_NONE     0xFF

/* ABI：预编译库引用的音频使能标志（符号名不可改） */
bool audio_enable = true;

/* 串口设备实例：由 init 建立 */
static struct bflb_device_s *s_uart_dev = NULL;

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

/* TX 互斥：串行化所有发送，保证一次调用的整帧不被其它帧穿插 */
static SemaphoreHandle_t s_uart_tx_mutex = NULL;

/* TX 环形缓冲：单生产者（持 mutex 的任务）+ 单消费者（UART ISR）。
 * 生产者更新 head/count 时关中断，ISR 只更新 tail/count。 */
static uint8_t s_tx_ring[AXK_UART_TX_RING_SIZE];
static volatile uint32_t s_tx_head;
static volatile uint32_t s_tx_tail;
static volatile uint32_t s_tx_count;
static SemaphoreHandle_t s_tx_space_sem = NULL;
static bool s_tx_ring_ready = false;

/* 最近一次 RX 字节到达时刻（ISR 更新，供工厂模式能量流停止检测） */
static volatile uint32_t s_last_uart_rx_tick = 0;

/**
 * @brief 端口号转 SDK 设备名。
 */
static const char *uart_device_name(uint8_t port)
{
    switch (port) {
    case 0:
        return BFLB_NAME_UART0;
    case 1:
        return BFLB_NAME_UART1;
    case 2:
        return BFLB_NAME_UART2;
    default:
        return NULL;
    }
}

/**
 * @brief 端口号与方向转引脚选路功能号。
 *
 * BL616CL 的 GPIO 与 UART 之间为可编程信号矩阵：bflb_gpio_uart_init() 把功能号
 * 写入槽位 (引脚号 % 12)，同一功能出现在多个槽位时自动清掉旧槽位。
 */
static uint8_t uart_pin_func(uint8_t port, bool is_tx)
{
    static const uint8_t tx_func[3] = {
        GPIO_UART_FUNC_UART0_TX, GPIO_UART_FUNC_UART1_TX, GPIO_UART_FUNC_UART2_TX
    };
    static const uint8_t rx_func[3] = {
        GPIO_UART_FUNC_UART0_RX, GPIO_UART_FUNC_UART1_RX, GPIO_UART_FUNC_UART2_RX
    };

    return is_tx ? tx_func[port] : rx_func[port];
}

/**
 * @brief 发送中断：把环形缓冲中的数据搬进 TX FIFO。
 *
 * 进入时先屏蔽 TX FIFO 中断；搬完后若环形缓冲仍有数据则重新放开，
 * 等 FIFO 再次降到阈值以下时继续搬。环形缓冲空时保持屏蔽，由发送方入队后放开。
 */
static void uart_tx_drain_fifo_from_isr(void)
{
    BaseType_t woken = pdFALSE;
    int fifo_free;

    bflb_uart_txint_mask(s_uart_dev, true);

    /* 该寄存器字段是 TX FIFO 剩余可写槽位（SDK 的 bflb_uart_putchar 在字段为 0 时
     * 等待，即 FIFO 满）；不要按“已用字节数”再取反。 */
    fifo_free = bflb_uart_feature_control(s_uart_dev, UART_CMD_GET_TX_FIFO_CNT, 0);
    if (fifo_free < 0) {
        fifo_free = 0;
    }
    if (fifo_free > AXK_UART_TX_FIFO_DEPTH) {
        fifo_free = AXK_UART_TX_FIFO_DEPTH;
    }

    uint32_t n = (s_tx_count < (uint32_t)fifo_free) ? s_tx_count : (uint32_t)fifo_free;

    for (uint32_t i = 0; i < n; i++) {
        bflb_uart_putchar(s_uart_dev, s_tx_ring[s_tx_tail]);
        s_tx_tail++;
        if (s_tx_tail >= AXK_UART_TX_RING_SIZE) {
            s_tx_tail = 0;
        }
    }
    s_tx_count -= n;

    if (s_tx_count > 0) {
        bflb_uart_txint_mask(s_uart_dev, false);
    }
    if (s_tx_space_sem != NULL) {
        xSemaphoreGiveFromISR(s_tx_space_sem, &woken);
    }
    portYIELD_FROM_ISR(woken);
}

/**
 * @brief 取走 RX FIFO 中已到达的数据并交付回调。
 */
static void uart_rx_drain_fifo(void)
{
    uint8_t data_buf[AXK_UART_RX_BATCH_MAX];
    uint16_t len = 0;

    while (len < AXK_UART_RX_BATCH_MAX && bflb_uart_rxavailable(s_uart_dev)) {
        int ch = bflb_uart_getchar(s_uart_dev);
        if (ch < 0) {
            break;
        }
        data_buf[len++] = (uint8_t)ch;
    }

    if (len == 0) {
        return;
    }

    s_last_uart_rx_tick = (uint32_t)xTaskGetTickCountFromISR();
    if (s_rx_cb != NULL) {
        s_rx_cb(s_uart_port, data_buf, len, s_rx_arg);
    }
    if (s_rx_observer != NULL) {
        s_rx_observer(s_uart_port, data_buf, len, s_rx_observer_arg);
    }
}

/**
 * @brief UART 中断服务：FIFO 阈值与 RTO 超时均触发取数。
 */
static void uart_isr(int irq, void *arg)
{
    uint32_t intstatus;

    (void)irq;
    (void)arg;

    intstatus = bflb_uart_get_intstatus(s_uart_dev);
    if (intstatus & UART_INTSTS_TX_FIFO) {
        uart_tx_drain_fifo_from_isr();
    }
    if (intstatus & UART_INTSTS_RTO) {
        bflb_uart_int_clear(s_uart_dev, UART_INTCLR_RTO);
    }
    if (intstatus & (UART_INTSTS_RX_FIFO | UART_INTSTS_RTO)) {
        uart_rx_drain_fifo();
    }
}

/**
 * @brief 获取最近一次 RX 字节到达时刻（HAL 契约）。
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
    struct bflb_device_s *gpio;
    struct bflb_uart_config_s uart_cfg;
    const char *dev_name;

    if (cfg == NULL || cb == NULL) {
        return -1;
    }
    dev_name = uart_device_name(cfg->port);
    if (dev_name == NULL || cfg->tx_pin == AXK_UART_PIN_NONE || cfg->rx_pin == AXK_UART_PIN_NONE) {
        return -1;
    }
    s_uart_dev = bflb_device_get_by_name(dev_name);
    if (s_uart_dev == NULL) {
        return -1;
    }

    s_uart_port = cfg->port;
    s_rx_cb = cb;
    s_rx_arg = arg;

    /* 引脚选路：按调用方给出的引脚组合（板配置提供），不复用 SDK 板级默认脚 */
    gpio = bflb_device_get_by_name(BFLB_NAME_GPIO);
    if (gpio == NULL) {
        return -1;
    }
    bflb_gpio_uart_init(gpio, cfg->tx_pin, uart_pin_func(cfg->port, true));
    bflb_gpio_uart_init(gpio, cfg->rx_pin, uart_pin_func(cfg->port, false));

    memset(&uart_cfg, 0, sizeof(uart_cfg));
    uart_cfg.baudrate = cfg->baudrate;
    uart_cfg.data_bits = UART_DATA_BITS_8;
    uart_cfg.stop_bits = UART_STOP_BITS_1;
    uart_cfg.parity = UART_PARITY_NONE;
    uart_cfg.bit_order = UART_LSB_FIRST;
    uart_cfg.flow_ctrl = (cfg->flow_ctrl == AXK_HAL_UART_FLOW_RTS_CTS) ? UART_FLOWCTRL_CTS : 0;
    uart_cfg.tx_fifo_threshold = AXK_UART_TX_FIFO_TH;
    uart_cfg.rx_fifo_threshold = AXK_UART_RX_FIFO_TH;
    bflb_uart_init(s_uart_dev, &uart_cfg);

    /* 接收中断保持屏蔽，待消费端就绪后由 rx_enable 打开；发送中断先屏蔽，
     * 由发送方入队后放开。 */
    bflb_uart_rxint_mask(s_uart_dev, true);
    bflb_uart_txint_mask(s_uart_dev, true);
    bflb_uart_feature_control(s_uart_dev, UART_CMD_SET_RTO_VALUE, AXK_UART_RTO_VALUE);

    s_tx_head = 0;
    s_tx_tail = 0;
    s_tx_count = 0;

    if (s_uart_tx_mutex == NULL) {
        s_uart_tx_mutex = xSemaphoreCreateMutex();
    }
    if (s_uart_tx_mutex == NULL) {
        return -1;
    }
    if (s_tx_space_sem == NULL) {
        s_tx_space_sem = xSemaphoreCreateBinary();
    }
    if (s_tx_space_sem == NULL) {
        return -1;
    }

    return 0;
}

/**
 * @brief 使能串口 RX（HAL 契约）。
 *
 * 先挂中断处理、再放开中断屏蔽，避免"中断已开但处理函数未挂"的窗口。
 * 发送环形缓冲也在此刻切换为中断发送；此前的 7014 就绪探测仍走轮询。
 */
int axk_hal_uart_rx_enable(void)
{
    if (s_uart_dev == NULL) {
        return -1;
    }
    bflb_irq_attach(s_uart_dev->irq_num, uart_isr, NULL);
    bflb_irq_enable(s_uart_dev->irq_num);
    s_tx_ring_ready = true;
    bflb_uart_rxint_mask(s_uart_dev, false);
    return 0;
}

/**
 * @brief 发送数据（HAL 契约）。
 *
 * 整帧原子：持互斥锁把数据写入发送环形缓冲，由 TX FIFO 中断搬到硬件。
 * 环形缓冲满时等待中断腾出空间；等待超时返回错误，不静默丢帧。
 */
int axk_hal_uart_send(uint8_t port, const uint8_t *data, uint16_t len)
{
    if (s_uart_dev == NULL || port != s_uart_port || data == NULL || len == 0) {
        return -1;
    }
    if (s_uart_tx_mutex == NULL || s_tx_space_sem == NULL) {
        return -1;
    }

    int ret = 0;

    if (!s_tx_ring_ready) {
        /* 7014 就绪探测阶段：中断尚未挂接，仍用轮询，保证小帧可靠送出。 */
        xSemaphoreTake(s_uart_tx_mutex, portMAX_DELAY);
        ret = bflb_uart_put_block(s_uart_dev, (uint8_t *)data, len);
        xSemaphoreGive(s_uart_tx_mutex);
    } else {
        xSemaphoreTake(s_uart_tx_mutex, portMAX_DELAY);

        uint16_t offset = 0;
        while (offset < len) {
            uint32_t free_bytes;
            uint32_t chunk;

            taskENTER_CRITICAL();
            free_bytes = AXK_UART_TX_RING_SIZE - s_tx_count;
            chunk = ((uint32_t)(len - offset) < free_bytes)
                        ? (uint32_t)(len - offset) : free_bytes;
            for (uint32_t i = 0; i < chunk; i++) {
                s_tx_ring[s_tx_head] = data[offset + i];
                s_tx_head++;
                if (s_tx_head >= AXK_UART_TX_RING_SIZE) {
                    s_tx_head = 0;
                }
            }
            if (chunk > 0) {
                s_tx_count += chunk;
                offset = (uint16_t)(offset + chunk);
                bflb_uart_txint_mask(s_uart_dev, false);
            }
            taskEXIT_CRITICAL();

            if (offset < len) {
                if (xSemaphoreTake(s_tx_space_sem,
                                   pdMS_TO_TICKS(AXK_UART_TX_WAIT_MS)) != pdTRUE) {
                    ret = -1;
                    break;
                }
            }
        }

        xSemaphoreGive(s_uart_tx_mutex);
    }

    return ret;
}

/**
 * @brief 切换波特率（HAL 契约）。
 *
 * 切换前排空发送环形缓冲与 TX FIFO；超时则丢弃残留，避免旧波特率数据
 * 串到新速率。调用方须在链路空闲时切换。
 */
int axk_hal_uart_set_baudrate(uint8_t port, uint32_t baudrate)
{
    if (s_uart_dev == NULL || port != s_uart_port || baudrate == 0) {
        return -1;
    }
    if (s_uart_tx_mutex == NULL) {
        return -1;
    }

    xSemaphoreTake(s_uart_tx_mutex, portMAX_DELAY);
    bflb_uart_txint_mask(s_uart_dev, true);

    uint32_t wait_ms = AXK_UART_TX_WAIT_MS;
    bool drained = false;
    while (wait_ms > 0) {
        int fifo_free = bflb_uart_feature_control(s_uart_dev, UART_CMD_GET_TX_FIFO_CNT, 0);
        bool busy = (getreg32(s_uart_dev->reg_base + UART_STATUS_OFFSET) &
                     UART_STS_UTX_BUS_BUSY) != 0;
        if (s_tx_count == 0 && fifo_free >= AXK_UART_TX_FIFO_DEPTH && !busy) {
            drained = true;
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(1));
        wait_ms--;
    }

    if (!drained) {
        /* 超时仍有未发数据：丢弃，避免旧波特率残留串到新速率。 */
        taskENTER_CRITICAL();
        s_tx_head = 0;
        s_tx_tail = 0;
        s_tx_count = 0;
        taskEXIT_CRITICAL();
        bflb_uart_feature_control(s_uart_dev, UART_CMD_CLR_TX_FIFO, 0);
    }

    bflb_uart_feature_control(s_uart_dev, UART_CMD_SET_BAUD_RATE, (size_t)baudrate);
    xSemaphoreGive(s_uart_tx_mutex);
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
    (void)axk_hal_uart_send(s_uart_port, (const uint8_t *)data, len);
}

/**
 * @brief OTA 数据发送（ABI：预编译库调用）。
 *
 * 与普通发送共用环形缓冲，避免 OTA 大块数据绕过队列造成帧间穿插。
 */
void uart_ota_send_data(char *data, uint16_t len)
{
    if (s_uart_dev == NULL || data == NULL || len == 0) {
        return;
    }
    (void)axk_hal_uart_send(s_uart_port, (const uint8_t *)data, len);
}

/**
 * @brief 设置串口波特率（ABI：预编译库调用）。
 *
 * 切换前刷新环形缓冲，丢弃半帧残留。
 */
void uart_set_baudrate(int baudrate)
{
    aiio_ring_buff_flush(&at_ring_buff_s);
    axk_hal_uart_set_baudrate(s_uart_port, (uint32_t)baudrate);
}

/* ════════════════ 发送门控（应用层事件驱动） ════════════════ */

/**
 * @brief 开启/关闭 DMA 发送门控。
 *
 * 发送路径为环形缓冲 + TX FIFO 中断，未启用 DMA 通道；本接口为空操作，
 * 保留给上层按契约调用。
 */
void axk_uart_dma_tx_enable(bool enable)
{
    (void)enable;
}

/**
 * @brief 冲刷残留 DMA 发送（命令通道发送前调用；无 DMA 通道，空操作）。
 */
void axk_uart_dma_tx_flush(void)
{
    /* no-op */
}

/**
 * @brief 协议命令发送前同步 UART TX 状态（HAL 契约）。
 */
void axk_hal_uart_cmd_tx_lock(void)
{
    /* 发送路径无残留 DMA 数据需要冲刷 */
}

/**
 * @brief 协议命令发送后释放 UART TX 状态（HAL 契约；空操作）。
 */
void axk_hal_uart_cmd_tx_unlock(void)
{
    /* no-op */
}
