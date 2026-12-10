/**
 * @file      led.c
 * @brief     BL616CL 参考配置：状态指示灯控制实现
 * @author    Master-Yang
 * @date      2026-09-15
 * @version   1.0.0
 *
 * 状态指示灯接底板网络 SPKLED（M64P GPIO23 / M64L GPIO21）。经可移植 GPIO PAL
 * 接口实现，不直接依赖芯片 SDK，对外接口为 axk_ws2812_on() / axk_ws2812_off()。
 */

#include <stdio.h>

#include "axk_hw_cfg.h"
#include "axk_pal/axk_pal_gpio.h"

static int s_led_init_done = 0;

/**
 * @brief 初始化状态指示灯引脚为输出并熄灭。
 */
void axk_ws2812_init(void)
{
    if (!s_led_init_done) {
        axk_pal_gpio_init(AXK_HW_PIN_LED_STATUS, AXK_GPIO_DIR_OUTPUT);
        axk_pal_gpio_set(AXK_HW_PIN_LED_STATUS, 0);
        s_led_init_done = 1;
    }
}

/**
 * @brief 点亮状态指示灯。
 */
void axk_ws2812_on(void)
{
    axk_ws2812_init();
    axk_pal_gpio_set(AXK_HW_PIN_LED_STATUS, 1);
}

/**
 * @brief 熄灭状态指示灯。
 */
void axk_ws2812_off(void)
{
    axk_ws2812_init();
    axk_pal_gpio_set(AXK_HW_PIN_LED_STATUS, 0);
}
