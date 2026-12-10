/**
 * @file      axk_hal_uart.h
 * @brief     应用层 HAL —— 串口接口契约
 * @author    Master-Yang
 * @date      2026-08-20
 * @version   1.0.0
 *
 * 设计原则：
 * - 通用串口能力，port 参数化：一个接口服务多个串口实例
 *   （语音通道 / MCP 独立串口等），实例含义由板配置决定。
 * - 芯片特化调优（DMA 门控 / 命令锁 / OTA flush）属于实现细节，
 *   不暴露到本接口。
 * - RX 以字节流回调交付，帧解析/组帧归消费者。
 * - 引脚与波特率由调用方通过 cfg 传入（板配置提供），本层不读产品配置。
 * - 返回值约定：0 = 成功，负值 = 错误码。
 * - RX 回调运行在 UART 中断上下文，回调内禁止阻塞。
 */

#ifndef AXK_HAL_UART_H
#define AXK_HAL_UART_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* 流控模式 */
#define AXK_HAL_UART_FLOW_NONE    0
#define AXK_HAL_UART_FLOW_RTS_CTS 1

/* 串口配置（由调用方从板配置获取后传入） */
typedef struct {
    uint8_t  port;       /* 串口号（0/1/...），含义由板配置决定 */
    uint8_t  tx_pin;     /* TX 引脚 */
    uint8_t  rx_pin;     /* RX 引脚 */
    uint8_t  cts_pin;    /* CTS 引脚（无流控填 0xFF） */
    uint8_t  rts_pin;    /* RTS 引脚（无流控填 0xFF） */
    uint32_t baudrate;   /* 波特率 */
    uint8_t  flow_ctrl;  /* AXK_HAL_UART_FLOW_* */
} axk_hal_uart_cfg_t;

/* RX 数据回调：运行在 UART 中断上下文，禁止阻塞；
 * 需要处理的数据应拷贝或投递到任务 */
typedef void (*axk_hal_uart_rx_cb_t)(uint8_t port, const uint8_t *data,
                                     uint16_t len, void *arg);

/* RX 观察者：与主 RX 回调并行收到同一批字节，不消费数据；
 * 用于芯片层旁路解析（例如语音模组产测应答）。运行在 UART 中断上下文。 */
typedef void (*axk_hal_uart_rx_observer_t)(uint8_t port, const uint8_t *data,
                                           uint16_t len, void *arg);

/** @brief 注册/注销 RX 观察者（cb=NULL 注销）。 */
int axk_hal_uart_set_rx_observer(axk_hal_uart_rx_observer_t cb, void *arg);

/** @brief 读取当前 RX 观察者，用于临时接管后恢复原观察者。 */
int axk_hal_uart_get_rx_observer(axk_hal_uart_rx_observer_t *cb, void **arg);

/**
 * @brief  初始化串口并注册 RX 回调。
 * @param[in]  cfg  串口配置（不可为 NULL）
 * @param[in]  cb   RX 数据回调（不可为 NULL）
 * @param[in]  arg  回调上下文参数
 * @return  0 成功；负值错误码
 */
int axk_hal_uart_init(const axk_hal_uart_cfg_t *cfg,
                      axk_hal_uart_rx_cb_t cb, void *arg);

/**
 * @brief  使能串口 RX（注册回调并开启接收中断）。
 * @note   初始化默认不使能 RX；调用方须在消费端（读取任务）就绪后再使能，
 *         避免外设持续上报时接收处理落在未就绪状态。
 * @return  0 成功；负值错误码
 */
int axk_hal_uart_rx_enable(void);

/**
 * @brief  通过指定串口发送数据。
 * @param[in]  port 串口号
 * @param[in]  data 数据（不可为 NULL）
 * @param[in]  len  数据长度
 * @return  0 成功；负值错误码
 */
int axk_hal_uart_send(uint8_t port, const uint8_t *data, uint16_t len);

/**
 * @brief  切换指定串口的波特率。
 * @param[in]  port     串口号
 * @param[in]  baudrate 目标波特率
 * @return  0 成功；负值错误码
 */
int axk_hal_uart_set_baudrate(uint8_t port, uint32_t baudrate);

/**
 * @brief  协议命令发送前同步 UART TX 状态。
 * @note   语义为"命令通道发送前就绪"（如冲刷残留 DMA 等芯片特化处理），
 *         与具体机制解耦，实现方决定细节。
 */
void axk_hal_uart_cmd_tx_lock(void);

/**
 * @brief  协议命令发送后释放 UART TX 状态。
 */
void axk_hal_uart_cmd_tx_unlock(void);

/**
 * @brief  获取最近一次 RX 字节到达时刻（平台 tick 基准）。
 * @return  最近 RX 活动时刻
 * @note   用于产测能量流停止检测等场景；tick 基准与平台一致。
 */
uint32_t axk_hal_uart_get_last_rx_tick(void);

#endif /* AXK_HAL_UART_H */
