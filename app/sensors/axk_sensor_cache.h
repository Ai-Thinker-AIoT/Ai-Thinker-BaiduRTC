/**
 * @file      axk_sensor_cache.h
 * @brief     CH32 上报的温湿度缓存
 * @author    xemowo (xemowo@qq.com)
 * @date      2026-12-11
 * @version   1.0.0
 */

#ifndef AXK_SENSOR_CACHE_H
#define AXK_SENSOR_CACHE_H

#include <stdint.h>

void axk_sensor_cache_set(int16_t temp_x10, uint16_t rh_x10);
int axk_sensor_cache_get(int16_t *temp_x10, uint16_t *rh_x10);
void axk_sensor_cache_clear(void);

#endif /* AXK_SENSOR_CACHE_H */
