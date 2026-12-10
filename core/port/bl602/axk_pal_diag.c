// 平台诊断打点实现：BL602 RETRAM 诊断区。
#include "axk_pal/axk_pal_diag.h"

#define AXK_PAL_DIAG_RETRAM_BASE  0x40010100U

// 写入平台诊断区指定槽位。
void axk_pal_diag_set(uint32_t slot, uint32_t value)
{
    ((volatile uint32_t *)AXK_PAL_DIAG_RETRAM_BASE)[slot] = value;
}

// 读取平台诊断区指定槽位。
uint32_t axk_pal_diag_get(uint32_t slot)
{
    return ((volatile uint32_t *)AXK_PAL_DIAG_RETRAM_BASE)[slot];
}
