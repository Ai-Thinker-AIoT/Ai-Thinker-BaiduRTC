/**
 * @file      axk_sht30.c
 * @brief     SHT30 温湿度传感器驱动实现
 * @author    Master-Yang
 * @date      2026-12-01
 * @version   1.0.0
 *
 * 时序（SHT30 数据手册）：
 * 1. 主机发送单次测量命令 0x2C06（高重复性，不拉低 SCL）；
 * 2. 等待 20 ms（高重复性典型 12.5 ms，最大 15 ms）；
 * 3. 主机直接读 6 字节：T_MSB、T_LSB、T_CRC、RH_MSB、RH_LSB、RH_CRC；
 * 4. CRC8 多项式 0x31、初值 0xFF；
 * 5. T = -45 + 175 * S_T / 65535，RH = 100 * S_RH / 65535。
 */

#include <stddef.h>
#include <stdint.h>

#include "FreeRTOS.h"
#include "task.h"

#include "axk_sht30.h"
#include "axk_hal_i2c.h"
#include "axk_hw_cfg.h"

#define AXK_SHT30_ADDR             0x44
#define AXK_SHT30_CMD_MEASURE_H    0x2C
#define AXK_SHT30_CMD_MEASURE_L    0x06
#define AXK_SHT30_MEASURE_DELAY_MS 20
#define AXK_SHT30_RETRY            3

static uint8_t s_axk_sht30_inited = 0;

/* CRC8：多项式 0x31，初值 0xFF，不含反射 */
static uint8_t axk_sht30_crc8(const uint8_t *data, size_t len)
{
    uint8_t crc = 0xFF;

    for (size_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (uint8_t bit = 0; bit < 8; bit++) {
            if (crc & 0x80) {
                crc = (uint8_t)((crc << 1) ^ 0x31);
            } else {
                crc = (uint8_t)(crc << 1);
            }
        }
    }

    return crc;
}

int axk_sht30_init(void)
{
    if (s_axk_sht30_inited) {
        return 0;
    }

    const axk_hal_i2c_cfg_t cfg = {
        .port = AXK_HW_I2C0_PORT,
        .sda_pin = AXK_HW_I2C0_SDA_PIN,
        .scl_pin = AXK_HW_I2C0_SCL_PIN,
        .speed_hz = AXK_HW_I2C0_SPEED_HZ,
    };
    int ret = axk_hal_i2c_init(&cfg);
    if (ret != 0) {
        return ret;
    }

    s_axk_sht30_inited = 1;
    return 0;
}

int axk_sht30_read(float *temperature, float *humidity)
{
    if (temperature == NULL || humidity == NULL) {
        return -1;
    }

    int ret = axk_sht30_init();
    if (ret != 0) {
        return ret;
    }

    const uint8_t cmd[2] = {AXK_SHT30_CMD_MEASURE_H, AXK_SHT30_CMD_MEASURE_L};
    uint8_t raw[6];

    for (int attempt = 0; attempt < AXK_SHT30_RETRY; attempt++) {
        ret = axk_hal_i2c_write(AXK_HW_I2C0_PORT, AXK_SHT30_ADDR,
                                cmd, sizeof(cmd));
        if (ret != 0) {
            continue;
        }

        vTaskDelay(pdMS_TO_TICKS(AXK_SHT30_MEASURE_DELAY_MS));

        ret = axk_hal_i2c_read(AXK_HW_I2C0_PORT, AXK_SHT30_ADDR,
                               raw, sizeof(raw));
        if (ret != 0) {
            continue;
        }

        if (axk_sht30_crc8(&raw[0], 2) != raw[2] ||
            axk_sht30_crc8(&raw[3], 2) != raw[5]) {
            ret = -2;
            continue;
        }

        uint16_t t_raw = ((uint16_t)raw[0] << 8) | raw[1];
        uint16_t h_raw = ((uint16_t)raw[3] << 8) | raw[4];

        *temperature = -45.0f + 175.0f * (float)t_raw / 65535.0f;
        *humidity = 100.0f * (float)h_raw / 65535.0f;
        return 0;
    }

    return (ret != 0) ? ret : -2;
}
