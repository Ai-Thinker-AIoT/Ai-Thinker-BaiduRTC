/**
 * @file      axk_pal_gpio.c
 * @brief     BL616CL GPIO PAL 实现。
 * @author    Master-Yang
 * @date      2026-09-11
 * @version   1.0.0
 *
 * 将 GPIO PAL 接口映射到目标 SDK 的 lhal GPIO 驱动。
 * 输出引脚不使能内部上下拉。
 */

#include "bflb_gpio.h"

#include "axk_pal/axk_pal_gpio.h"

/* GPIO 设备句柄（首次使用时惰性获取） */
static struct bflb_device_s *s_gpio_dev;

// 获取 GPIO 设备句柄。
static struct bflb_device_s *axk_gpio_dev(void)
{
    if (s_gpio_dev == NULL) {
        s_gpio_dev = bflb_device_get_by_name("gpio");
    }
    return s_gpio_dev;
}

// 将 GPIO 引脚初始化为输入或输出模式。
int axk_pal_gpio_init(uint8_t pin, int direction)
{
    struct bflb_device_s *gpio = axk_gpio_dev();

    if (gpio == NULL) {
        return -1;
    }

    if (direction == AXK_GPIO_DIR_OUTPUT) {
        bflb_gpio_init(gpio, pin, GPIO_OUTPUT | GPIO_SMT_EN | GPIO_DRV_0);
    } else {
        bflb_gpio_init(gpio, pin, GPIO_INPUT | GPIO_SMT_EN | GPIO_DRV_0);
    }
    return 0;
}

// 设置 GPIO 引脚的输出电平。
int axk_pal_gpio_set(uint8_t pin, int value)
{
    struct bflb_device_s *gpio = axk_gpio_dev();

    if (gpio == NULL) {
        return -1;
    }

    if (value) {
        bflb_gpio_set(gpio, pin);
    } else {
        bflb_gpio_reset(gpio, pin);
    }
    return 0;
}

// 读取 GPIO 引脚的输入电平。
int axk_pal_gpio_get(uint8_t pin)
{
    struct bflb_device_s *gpio = axk_gpio_dev();

    if (gpio == NULL) {
        return -1;
    }

    return bflb_gpio_read(gpio, pin) ? 1 : 0;
}
