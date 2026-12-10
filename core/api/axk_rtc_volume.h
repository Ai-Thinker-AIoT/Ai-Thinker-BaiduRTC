/**
 * @file    axk_rtc_volume.h
 * @brief   百度 RTC 统一音量控制模块。
 * @author  Master-Yang
 * @date    2026-07-21
 * @version 1.0.0
 */

#ifndef AXK_RTC_VOLUME_H
#define AXK_RTC_VOLUME_H

#include <stdint.h>
#include "axk_pal/axk_pal_volume_type.h"

#ifdef __cplusplus
extern "C" {
#endif

/* 音量百分比持久化键：恢复出厂的清理清单按此键删除，使音量回到默认值。 */
#define AXK_VOLUME_KV_KEY "axk_vol_pct"

/** @brief 按百分比（0-100）设置音量，持久化到 Flash，并立即应用到硬件。
 *
 *  @param[in]  pct   音量百分比（0-100）。
 *  @return     N/A
 *  @retval     N/A
 *  @note       该值会持久化到 Flash，以便重启后保持。
 *  @see        axk_volume_get_pct(), axk_volume_apply()
 */
void axk_volume_set(axk_pct_volume_t pct);

/** @brief 从缓存获取当前音量百分比。
 *
 *  @param[in]  N/A
 *  @return     当前音量百分比。
 *  @retval     N/A
 *  @note       返回缓存值，不读取硬件。
 *  @see        axk_volume_set()
 */
axk_pct_volume_t axk_volume_get_pct(void);

/** @brief 音量增加 10%。
 *
 *  @param[in]  N/A
 *  @return     N/A
 *  @retval     N/A
 *  @note       音量上限被限制为 100%。
 *  @see        axk_volume_down(), axk_volume_set()
 */
void axk_volume_up(void);

/** @brief 音量减少 10%。
 *
 *  @param[in]  N/A
 *  @return     N/A
 *  @retval     N/A
 *  @note       音量下限被限制为 0%。
 *  @see        axk_volume_up(), axk_volume_set()
 */
void axk_volume_down(void);

/** @brief 开机时从 Flash 恢复音量。
 *
 *  @param[in]  N/A
 *  @return     N/A
 *  @retval     N/A
 *  @note       在系统初始化期间调用一次，以恢复已持久化的音量。
 *  @see        axk_volume_set()
 */
void axk_volume_apply(void);

/** @brief 便捷接口：使用普通 int（0-100）设置音量。
 *
 *  @param[in]  pct   以普通 int 表示的音量百分比（0-100）。
 *  @return     N/A
 *  @retval     N/A
 *  @note       内部将 int 转换为 axk_pct_volume_t 并调用 axk_volume_set()。
 *  @see        axk_volume_set(), axk_volume_get_pct_int()
 */
void axk_volume_set_int(int pct);

/** @brief 便捷接口：以普通 int 获取音量。
 *
 *  @param[in]  N/A
 *  @return     以普通 int 表示的当前音量百分比。
 *  @retval     N/A
 *  @note       封装 axk_volume_get_pct() 并做 int 转换。
 *  @see        axk_volume_get_pct(), axk_volume_set_int()
 */
int axk_volume_get_pct_int(void);

#ifdef __cplusplus
}
#endif

#endif /* AXK_RTC_VOLUME_H */
