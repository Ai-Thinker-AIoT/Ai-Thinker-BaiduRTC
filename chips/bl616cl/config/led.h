/**
 * @file      led.h
 * @brief     BL616CL 参考配置：WS2812 灯链控制接口
 * @author    Master-Yang
 * @date      2026-09-15
 * @version   1.0.0
 */

#ifndef __AXK_LED_H
#define __AXK_LED_H

#include <stdint.h>

void axk_ws2812_init(void);
void axk_ws2812_on(void);
void axk_ws2812_off(void);
uint8_t axk_led_set_device(uint8_t dev, uint8_t on);
void axk_led_set_mask(uint8_t mask, uint8_t level);

#endif /* __AXK_LED_H */
