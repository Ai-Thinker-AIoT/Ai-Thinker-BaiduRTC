/**
 * @file      axk_hal_boot_bl602.c
 * @brief     BL602 系统生命周期 HAL 实现
 * @author    Master-Yang
 * @date      2026-08-24
 * @version   1.0.0
 *
 * 实现 app/hal/api/axk_hal_boot.h 契约：
 * - init：芯片系统级初始化（时钟/内存）与网络栈就绪；
 * - reset：软件复位；
 * - get_reset_reason：基于 RETRAM 诊断槽的保守判定
 *   （BL602 硬件复位原因 API 在启动前被清除，不可信）；
 * - get_sdk_version：返回 SDK 版本宏。
 */

#include <stdbool.h>
#include <stdint.h>

#include <lwip/tcpip.h>

#include "bl_sys.h"
#include "axk_hal_boot.h"
#include "axk_pal/axk_pal_diag.h"

/* 诊断槽位（与项目诊断约定一致，见 core/port/bl602 实现） */
#define DIAG_SLOT_PRE_CRASH       5
#define DIAG_SLOT_LAST_FEED_TICK  15

/* PRE_CRASH 标记值 */
#define DIAG_PRE_CRASH_PLAY_RING   0xB001
#define DIAG_PRE_CRASH_PRINT_RING  0xB003

/**
 * @brief 系统级初始化（HAL 契约）。
 */
int axk_hal_boot_init(void)
{
    int ret;

    ret = bl_sys_init();
    if (ret != 0) {
        return ret;
    }
    tcpip_init(NULL, NULL);
    return 0;
}

/**
 * @brief 软件复位（HAL 契约）。
 */
void axk_hal_boot_reset(void)
{
    bl_sys_reset_system();
}

/**
 * @brief 获取复位原因（HAL 契约）。
 *
 * 判定规则（保守）：
 * - PRE_CRASH 槽有崩溃标记 → 异常复位；
 * - 喂狗时间线槽未写入（0 / 0xFFFFFFFF）→ 冷启动；
 * - 其余（有有效喂狗时间线）→ 热复位或看门狗超时，
 *   当前埋点无法进一步区分，如实返回 WARM。
 */
axk_hal_boot_reason_t axk_hal_boot_get_reset_reason(void)
{
    uint32_t pre_crash;
    uint32_t last_feed;

    pre_crash = axk_pal_diag_get(DIAG_SLOT_PRE_CRASH);
    last_feed = axk_pal_diag_get(DIAG_SLOT_LAST_FEED_TICK);

    if (pre_crash == DIAG_PRE_CRASH_PLAY_RING ||
        pre_crash == DIAG_PRE_CRASH_PRINT_RING) {
        return AXK_HAL_BOOT_REASON_EXCEPTION;
    }
    if (last_feed == 0 || last_feed == 0xFFFFFFFFu) {
        return AXK_HAL_BOOT_REASON_COLD;
    }
    return AXK_HAL_BOOT_REASON_WARM;
}

/**
 * @brief 获取 SDK 版本字符串（HAL 契约）。
 */
int axk_hal_boot_get_sdk_version(const char **ver)
{
    if (ver == NULL) {
        return -1;
    }
#ifdef BL_SDK_VER
    *ver = BL_SDK_VER;
#else
    *ver = "unknown";
#endif
    return 0;
}
