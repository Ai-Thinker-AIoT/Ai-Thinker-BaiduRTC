/**
 * @file      axk_hal_i2c_bl616cl.c
 * @brief     BL616CL I2C 主机接口实现
 * @author    Master-Yang
 * @date      2026-12-01
 * @version   1.0.0
 *
 * 职责：把 app/hal/api/axk_hal_i2c.h 的契约映射到 bouffalo_sdk 的
 * bflb_i2c 驱动。引脚复用与速率由调用方传入，不在本文件写死板级配置。
 */

#include <stddef.h>
#include <stdint.h>

#include "axk_hal_i2c.h"
#include "bflb_gpio.h"
#include "bflb_i2c.h"

#define AXK_HAL_I2C_PORT_MAX     2
#define AXK_HAL_I2C_XFER_MAX     1024

/* 每个 I2C 实例的 SDK 设备句柄，未初始化为 NULL */
static struct bflb_device_s *s_axk_i2c_dev[AXK_HAL_I2C_PORT_MAX];

int axk_hal_i2c_init(const axk_hal_i2c_cfg_t *cfg)
{
    if (cfg == NULL || cfg->port >= AXK_HAL_I2C_PORT_MAX ||
        cfg->speed_hz == 0) {
        return -1;
    }

    struct bflb_device_s *gpio = bflb_device_get_by_name("gpio");
    struct bflb_device_s *i2c = bflb_device_get_by_name(
        (cfg->port == 0) ? "i2c0" : "i2c1");
    if (gpio == NULL || i2c == NULL) {
        return -2;
    }

    uint32_t pin_func = (cfg->port == 0) ? GPIO_FUNC_I2C0 : GPIO_FUNC_I2C1;
    uint32_t pin_cfg = pin_func | GPIO_ALTERNATE | GPIO_PULLUP |
                       GPIO_SMT_EN | GPIO_DRV_1;

    bflb_gpio_init(gpio, cfg->sda_pin, pin_cfg);
    bflb_gpio_init(gpio, cfg->scl_pin, pin_cfg);
    bflb_i2c_init(i2c, cfg->speed_hz);

    s_axk_i2c_dev[cfg->port] = i2c;
    return 0;
}

int axk_hal_i2c_write(uint8_t port, uint8_t addr7, const uint8_t *data,
                      size_t len)
{
    if (port >= AXK_HAL_I2C_PORT_MAX || s_axk_i2c_dev[port] == NULL ||
        data == NULL || len == 0 || len > AXK_HAL_I2C_XFER_MAX) {
        return -1;
    }

    struct bflb_i2c_msg_s msg = {
        .addr = addr7,
        .flags = 0,
        .buffer = (uint8_t *)data,
        .length = (uint16_t)len,
    };
    int ret = bflb_i2c_transfer(s_axk_i2c_dev[port], &msg, 1);

    return (ret < 0) ? ret : 0;
}

int axk_hal_i2c_read(uint8_t port, uint8_t addr7, uint8_t *data, size_t len)
{
    if (port >= AXK_HAL_I2C_PORT_MAX || s_axk_i2c_dev[port] == NULL ||
        data == NULL || len == 0 || len > AXK_HAL_I2C_XFER_MAX) {
        return -1;
    }

    struct bflb_i2c_msg_s msg = {
        .addr = addr7,
        .flags = I2C_M_READ,
        .buffer = data,
        .length = (uint16_t)len,
    };
    int ret = bflb_i2c_transfer(s_axk_i2c_dev[port], &msg, 1);

    return (ret < 0) ? ret : 0;
}

int axk_hal_i2c_write_read(uint8_t port, uint8_t addr7, const uint8_t *cmd,
                           size_t cmd_len, uint8_t *data, size_t len)
{
    if (port >= AXK_HAL_I2C_PORT_MAX || s_axk_i2c_dev[port] == NULL ||
        cmd == NULL || cmd_len == 0 || cmd_len > AXK_HAL_I2C_XFER_MAX ||
        data == NULL || len == 0 || len > AXK_HAL_I2C_XFER_MAX) {
        return -1;
    }

    struct bflb_i2c_msg_s msgs[2];
    msgs[0].addr = addr7;
    msgs[0].flags = I2C_M_NOSTOP;
    msgs[0].buffer = (uint8_t *)cmd;
    msgs[0].length = (uint16_t)cmd_len;
    msgs[1].addr = addr7;
    msgs[1].flags = I2C_M_READ | I2C_M_NOSTART;
    msgs[1].buffer = data;
    msgs[1].length = (uint16_t)len;

    int ret = bflb_i2c_transfer(s_axk_i2c_dev[port], msgs, 2);

    return (ret < 0) ? ret : 0;
}
