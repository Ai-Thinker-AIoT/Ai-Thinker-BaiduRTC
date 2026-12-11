/**
 * @file      axk_sensor_cache.c
 * @brief     CH32 上报的温湿度缓存
 * @author    xemowo (xemowo@qq.com)
 * @date      2026-12-11
 * @version   1.0.0
 *
 * CH32 在 CH32 模式下每 2 秒上报一次 SHT30 读数；M64 在线语音查询时
 * 直接读这份缓存。超过 10 秒未更新视为无效，避免播报过期数据。
 */

#include <stddef.h>

#include "axk_sensor_cache.h"
#include "axk_pal/axk_pal_task.h"

#define AXK_SENSOR_CACHE_TTL_MS 10000U

static volatile int16_t  s_temp_x10;
static volatile uint16_t s_rh_x10;
static volatile uint32_t s_update_ms;
static volatile uint8_t  s_valid;

void axk_sensor_cache_set(int16_t temp_x10, uint16_t rh_x10)
{
    s_temp_x10 = temp_x10;
    s_rh_x10 = rh_x10;
    s_update_ms = axk_task_get_tick_ms();
    s_valid = 1U;
}

int axk_sensor_cache_get(int16_t *temp_x10, uint16_t *rh_x10)
{
    uint32_t now;

    if (temp_x10 == NULL || rh_x10 == NULL || !s_valid) {
        return 0;
    }

    now = axk_task_get_tick_ms();
    if ((uint32_t)(now - s_update_ms) > AXK_SENSOR_CACHE_TTL_MS) {
        return 0;
    }

    *temp_x10 = s_temp_x10;
    *rh_x10 = s_rh_x10;
    return 1;
}

void axk_sensor_cache_clear(void)
{
    s_valid = 0U;
}
