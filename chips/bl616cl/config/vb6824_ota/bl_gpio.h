/**
 * @file      bl_gpio.h
 * @brief     语音协议层 GPIO 接口声明头（仅用于协议层重建）
 * @author    Master-Yang
 * @date      2026-09-16
 * @version   1.0.0
 *
 * 语音协议层在语音模块升级期间以 GPIO 翻转作为进行中指示。本文件只提供声明，
 * 实现位于芯片层（映射到板级状态指示灯）。
 */

#ifndef AXK_BL_GPIO_SHIM_H
#define AXK_BL_GPIO_SHIM_H

#include <stdint.h>

/** @brief 配置引脚为输出。 */
void bl_gpio_enable_output(uint8_t pin, uint8_t pull_up, uint8_t pull_down);

/** @brief 设置引脚输出电平。 */
void bl_gpio_output_set(uint8_t pin, uint8_t value);

#endif /* AXK_BL_GPIO_SHIM_H */
