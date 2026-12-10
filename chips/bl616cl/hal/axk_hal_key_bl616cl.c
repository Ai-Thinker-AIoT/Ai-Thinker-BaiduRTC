/**
 * @file      axk_hal_key_bl616cl.c
 * @brief     BL616CL BOOT 按键 HAL 实现。
 * @author    Master-Yang
 * @date      2026-11-30
 * @version   1.0.0
 *
 * BOOT 键接 GPIO36（模组背部测试点 / SW3），外部 10 kΩ 下拉；
 * 按下为高电平，上电瞬间高电平会进入下载模式。
 */

#include "axk_hal_key.h"

#include "axk_hw_cfg.h"
#include "axk_pal/axk_pal_gpio.h"

int axk_hal_key_boot_init(void)
{
    return axk_pal_gpio_init(AXK_HW_PIN_BOOTSTRAP, AXK_GPIO_DIR_INPUT);
}

bool axk_hal_key_boot_pressed(void)
{
    return axk_pal_gpio_get(AXK_HW_PIN_BOOTSTRAP) == 1;
}
