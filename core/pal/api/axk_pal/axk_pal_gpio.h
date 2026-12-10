/**
 * @file      axk_pal_gpio.h
 * @brief     GPIO 控制平台抽象层。
 * @author    Master-Yang
 * @date      2026-07-21
 * @version   1.0.0
 */

#ifndef AXK_PAL_GPIO_H
#define AXK_PAL_GPIO_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define AXK_GPIO_DIR_INPUT   0
#define AXK_GPIO_DIR_OUTPUT  1

/** @brief 将 GPIO 引脚初始化为输入或输出。
 *
 *  @param[in] pin        引脚号。
 *  @param[in] direction  AXK_GPIO_DIR_INPUT 或 AXK_GPIO_DIR_OUTPUT。
 *  @return     返回操作状态。
 *  @retval     0    成功。
 *  @retval     -1   失败。
 *  @note       N/A。
 *  @see        axk_pal_gpio_set(), axk_pal_gpio_get()
 */
int axk_pal_gpio_init(uint8_t pin, int direction);

/** @brief 设置 GPIO 引脚的输出电平。
 *
 *  @param[in] pin    引脚号。
 *  @param[in] value  0 = 低电平，1 = 高电平。
 *  @return     返回操作状态。
 *  @retval     0    成功。
 *  @retval     -1   失败。
 *  @note       N/A。
 *  @see        axk_pal_gpio_init()
 */
int axk_pal_gpio_set(uint8_t pin, int value);

/** @brief 读取 GPIO 引脚的输入电平。
 *
 *  @param[in] pin  引脚号。
 *  @return     引脚状态（0 = 低电平，1 = 高电平）或失败时返回 -1。
 *  @retval     0    低电平。
 *  @retval     1    高电平。
 *  @retval     -1   失败。
 *  @note       N/A。
 *  @see        axk_pal_gpio_init()
 */
int axk_pal_gpio_get(uint8_t pin);

#ifdef __cplusplus
}
#endif

#endif /* AXK_PAL_GPIO_H */
