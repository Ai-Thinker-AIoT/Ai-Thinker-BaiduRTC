/**
 * @file      axk_pal_battery.c
 * @brief     BL602 电池电压采样 PAL 桩实现。
 * @author    Master-Yang
 * @date      2026-11-11
 * @version   1.0.0
 *
 * BL602 参考目标没有电池检测支路，接口固定返回失败，保证共享层命令可编译。
 */

#include "axk_pal/axk_pal_battery.h"

// 立即采样一次电池电压：本平台不支持。
int axk_pal_battery_read_mv(uint32_t *adc_mv, uint32_t *bat_mv)
{
    (void)adc_mv;
    (void)bat_mv;
    return -1;
}
