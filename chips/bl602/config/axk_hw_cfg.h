/**
 * @file      axk_hw_cfg.h
 * @brief     BL602 参考配置：硬件信号定义
 * @author    Master-Yang
 * @date      2026-08-24
 * @version   1.0.0
 *
 * 统一硬件信号名称：所有 GPIO / UART 引脚定义集中于此，
 * 禁止在各源文件中散写硬编码引脚号。
 */

#ifndef AXK_HW_CFG_H
#define AXK_HW_CFG_H

/* GPIO 引脚定义 */
#define AXK_HW_PIN_KEY_WAKEUP       8    /* 唤醒/功能按键 */
#define AXK_HW_PIN_LED_STATUS       17   /* 状态 LED（支持 MCP 控制） */

/* UART 配置：VB6824 语音模组通信 */
#define AXK_HW_UART_VB6824_ID       1
#define AXK_HW_UART_VB6824_TX_PIN   4
#define AXK_HW_UART_VB6824_RX_PIN   3
#define AXK_HW_UART_VB6824_CTS_PIN  255
#define AXK_HW_UART_VB6824_RTS_PIN  255
#define AXK_HW_UART_VB6824_BAUDRATE 2000000

#endif /* AXK_HW_CFG_H */
