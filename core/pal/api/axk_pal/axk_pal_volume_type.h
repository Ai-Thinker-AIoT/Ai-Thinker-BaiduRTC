/**
 * @file      axk_pal_volume_type.h
 * @brief     类型安全的音量新类型，防止百分比/硬件等级混淆。
 * @author    Master-Yang
 * @date      2026-07-21
 * @version   1.0.0
 */

#ifndef AXK_PAL_VOLUME_TYPE_H
#define AXK_PAL_VOLUME_TYPE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint8_t pct;
} axk_pct_volume_t;

typedef struct {
    uint8_t level;
} axk_vb_volume_t;

#define AXK_PCT(p)  ((axk_pct_volume_t){ .pct = (uint8_t)(p) })
#define AXK_VB(l)   ((axk_vb_volume_t){ .level = (uint8_t)(l) })

#define AXK_PCT_VAL(v)  ((v).pct)
#define AXK_VB_VAL(v)   ((v).level)

#ifdef __cplusplus
}
#endif

#endif /* AXK_PAL_VOLUME_TYPE_H */