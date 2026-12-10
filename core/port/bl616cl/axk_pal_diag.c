/**
 * @file      axk_pal_diag.c
 * @brief     BL616CL 平台诊断打点实现。
 * @author    Master-Yang
 * @date      2026-09-11
 * @version   1.0.0
 *
 * 诊断槽位存放在链接脚本中不参与启动搬运、也不参与启动清零的
 * `.nocache_noinit_ram` 段，因此软件复位后内容保留，可用于保存
 * 复位前的运行状态（崩溃标记、累计耗时、栈水位等）。
 */

#include <compiler/compiler_ld.h>

#include "axk_pal/axk_pal_diag.h"

/* 诊断槽位数量：取 32，覆盖既有编号 0-16 并留余量 */
#define AXK_PAL_DIAG_SLOT_COUNT 32

/* 复位后保留的诊断槽位（不初始化，避免启动流程清零） */
static volatile uint32_t s_diag_slots[AXK_PAL_DIAG_SLOT_COUNT]
    ATTR_NOCACHE_NOINIT_RAM_SECTION;

// 写入平台诊断区指定槽位。
void axk_pal_diag_set(uint32_t slot, uint32_t value)
{
    if (slot < AXK_PAL_DIAG_SLOT_COUNT) {
        s_diag_slots[slot] = value;
    }
}

// 读取平台诊断区指定槽位。
uint32_t axk_pal_diag_get(uint32_t slot)
{
    if (slot < AXK_PAL_DIAG_SLOT_COUNT) {
        return s_diag_slots[slot];
    }
    return 0;
}
