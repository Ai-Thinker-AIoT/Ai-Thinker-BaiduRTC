/**
 * @file      led.c
 * @brief     BL602 参考配置：状态 LED 控制实现
 * @date      2026-08-31
 * @version   1.0.0
 *
 * 状态 LED 接 GPIO12，低电平点亮、高电平熄灭（低电平有效）。
 * 通过可移植 GPIO PAL 接口实现，不直接依赖芯片 SDK。
 */

#include <stdio.h>

#include "axk_pal/axk_pal_gpio.h"

/* LED 控制引脚（低电平点亮） */
#define AXK_LED_GPIO_PIN 12

static int s_led_init_done = 0;

/**
 * @brief 初始化 LED 控制引脚为输出并默认熄灭。
 */
void axk_ws2812_init(void)
{
    if (!s_led_init_done) {
        axk_pal_gpio_init(AXK_LED_GPIO_PIN, AXK_GPIO_DIR_OUTPUT);
        axk_pal_gpio_set(AXK_LED_GPIO_PIN, 1);
        s_led_init_done = 1;
    }
}

/**
 * @brief 点亮状态 LED。
 */
void axk_ws2812_on(void)
{
    axk_ws2812_init();
    axk_pal_gpio_set(AXK_LED_GPIO_PIN, 0);
}

/**
 * @brief 熄灭状态 LED。
 */
void axk_ws2812_off(void)
{
    axk_ws2812_init();
    axk_pal_gpio_set(AXK_LED_GPIO_PIN, 1);
}
