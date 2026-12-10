/**
 * @file      axk_pal_battery.h
 * @brief     电池电压采样平台抽象层。
 * @author    Master-Yang
 * @date      2026-11-11
 * @version   1.0.0
 *
 * 板级电池检测支路：打开分压通路 → 采样 → 关闭分压通路，返回分压节点电压与
 * 还原后的电池电压。分压比、引脚与 ADC 通道由芯片 port 层按板级配置决定。
 */

#ifndef AXK_PAL_BATTERY_H
#define AXK_PAL_BATTERY_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief 立即采样一次电池电压。
 *
 *  @param[out] adc_mv  分压节点电压（mV），可为 NULL。
 *  @param[out] bat_mv  还原后的电池电压（mV），可为 NULL。
 *  @return     返回操作状态。
 *  @retval     0    成功。
 *  @retval     -1   本板不支持或采样失败。
 *  @note       调用期间短暂打开分压通路，返回前一定关闭。
 *  @see        N/A。
 */
int axk_pal_battery_read_mv(uint32_t *adc_mv, uint32_t *bat_mv);

#ifdef __cplusplus
}
#endif

#endif /* AXK_PAL_BATTERY_H */
