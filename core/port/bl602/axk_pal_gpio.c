/**
 * @file      axk_pal_gpio.c
 * @brief     BL602 GPIO PAL 实现。
 * @author    Master-Yang
 * @date      2026-07-21
 * @version   1.0.0
 */

#include "bl_gpio.h"

#include "axk_pal/axk_pal_gpio.h"

// 将 GPIO 引脚初始化为输入或输出模式。
int axk_pal_gpio_init(uint8_t pin, int direction)
{
    if (direction == AXK_GPIO_DIR_OUTPUT) {
        bl_gpio_enable_output(pin, 0, 0);
    } else {
        bl_gpio_enable_input(pin, 0, 0);
    }
    return 0;
}

// 设置 GPIO 引脚的输出电平。
int axk_pal_gpio_set(uint8_t pin, int value)
{
    bl_gpio_output_set(pin, (uint8_t)(value ? 1 : 0));
    return 0;
}

// 读取 GPIO 引脚的输入电平。
int axk_pal_gpio_get(uint8_t pin)
{
    return (int)bl_gpio_input_get_value(pin);
}
