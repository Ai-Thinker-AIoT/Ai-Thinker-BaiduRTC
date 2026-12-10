/**
 * @file      axk_rtc_volume_internal.h
 * @brief     音量换算函数（仅供内部使用）。
 * @author    Master-Yang
 * @date      2026-07-21
 * @version   1.0.0
 */

#ifndef AXK_RTC_VOLUME_INTERNAL_H
#define AXK_RTC_VOLUME_INTERNAL_H

#include "axk_pal/axk_pal_volume_type.h"

#ifdef __cplusplus
extern "C" {
#endif

#define AXK_VB6824_VOL_MIN  5
#define AXK_VB6824_VOL_MAX  31

axk_vb_volume_t axk_pct_to_vb(axk_pct_volume_t pct);
axk_pct_volume_t axk_vb_to_pct(axk_vb_volume_t vol);

#ifdef __cplusplus
}
#endif

#endif /* AXK_RTC_VOLUME_INTERNAL_H */