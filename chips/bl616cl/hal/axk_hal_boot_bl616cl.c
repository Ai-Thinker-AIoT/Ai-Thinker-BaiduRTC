/**
 * @file      axk_hal_boot_bl616cl.c
 * @brief     BL616CL 系统生命周期 HAL 实现
 * @author    Master-Yang
 * @date      2026-09-12
 * @version   1.0.0
 *
 * 实现 app/hal/api/axk_hal_boot.h 契约：
 * - init：板级初始化（Flash / 时钟 / 中断 / 控制台）与网络栈就绪，
 *   并在返回前读取复位原因；
 * - reset：软件复位，复位前写入复位原因，供下次启动区分；
 * - get_reset_reason：以芯片复位原因寄存器组为主，诊断区崩溃打点为交叉校验；
 * - get_sdk_version：返回 SDK 版本宏。
 *
 * 调用次序：本函数是应用启动的第一项，返回后 Flash 访问与网络栈必须可用。
 */

#include <stdbool.h>
#include <stdint.h>

#include <lwip/tcpip.h>

#include "board.h"
#include "bl_sys.h"
#include "bflb_mtd.h"
#include "lhal_version.h"
#include "sdk_version.h"

#include "axk_hal_boot.h"
#include "axk_pal/axk_pal_diag.h"

/* 诊断槽位（与项目诊断约定一致，见 core/port/bl616cl 实现） */
#define AXK_DIAG_SLOT_PRE_CRASH 5

/* PRE_CRASH 标记值（核心库在崩溃风险点写入） */
#define AXK_DIAG_PRE_CRASH_PLAY_RING  0xB001
#define AXK_DIAG_PRE_CRASH_PRINT_RING 0xB003

static axk_hal_boot_reason_t s_axk_boot_reason = AXK_HAL_BOOT_REASON_UNKNOWN;
static bool s_axk_boot_reason_valid;

/**
 * @brief  把芯片复位原因映射为平台无关复位原因。
 *
 * 说明：`BL_RST_HARDWARE_WATCHDOG` 也是复位原因槽位的兜底值——芯片在复位前
 * 无人显式声明原因时，启动流程会写入该值，因此它同时覆盖硬件看门狗与
 * 未分类的异常复位场景。
 */
static axk_hal_boot_reason_t axk_boot_map_reason(BL_RST_REASON_E reason)
{
    switch (reason) {
        case BL_RST_POWER_OFF:
            return AXK_HAL_BOOT_REASON_COLD;
        case BL_RST_HARDWARE_WATCHDOG:
        case BL_RST_SOFTWARE_WATCHDOG:
            return AXK_HAL_BOOT_REASON_WDT;
        case BL_RST_FATAL_EXCEPTION:
            return AXK_HAL_BOOT_REASON_EXCEPTION;
        case BL_RST_SOFTWARE:
        case BL_RST_HBN:
            return AXK_HAL_BOOT_REASON_WARM;
        case BL_RST_BOD:
            return AXK_HAL_BOOT_REASON_COLD;
        default:
            return AXK_HAL_BOOT_REASON_UNKNOWN;
    }
}

/**
 * @brief  系统级初始化（HAL 契约）。
 *
 * 次序依据 SDK 应用入口惯例：先读取复位原因（该步骤会清硬件复位事件位），
 * 再做板级初始化，最后启动网络栈。
 */
int axk_hal_boot_init(void)
{
    axk_hal_boot_reason_t reason;
    uint32_t pre_crash;

    bl_sys_rstinfo_init();
    reason = axk_boot_map_reason(bl_sys_rstinfo_get());

    /* 交叉校验：芯片侧仅软件复位会显式声明原因，异常复位缺少独立取值，
     * 核心库的崩溃前打点用于把这类复位从冷启动中区分出来。上电时诊断段
     * 内容未定义，存在命中确切标记值的极小概率误判，代价可接受。 */
    if (reason == AXK_HAL_BOOT_REASON_COLD || reason == AXK_HAL_BOOT_REASON_UNKNOWN) {
        pre_crash = axk_pal_diag_get(AXK_DIAG_SLOT_PRE_CRASH);
        if (pre_crash == AXK_DIAG_PRE_CRASH_PLAY_RING ||
            pre_crash == AXK_DIAG_PRE_CRASH_PRINT_RING) {
            reason = AXK_HAL_BOOT_REASON_EXCEPTION;
        }
    }

    s_axk_boot_reason = reason;
    s_axk_boot_reason_valid = true;

    board_init();
    /* 加载分区表：MTD 与文件系统按分区名查找（PSM/KEY/DATA 等），
     * 必须在业务侧存储初始化之前完成，否则按名查找以 magic 校验失败返回。 */
    bflb_mtd_init();
    tcpip_init(NULL, NULL);
    return 0;
}

/**
 * @brief  软件复位（HAL 契约）。
 */
void axk_hal_boot_reset(void)
{
    bl_sys_reset_system();
}

/**
 * @brief  获取复位原因（HAL 契约）。
 */
axk_hal_boot_reason_t axk_hal_boot_get_reset_reason(void)
{
    if (!s_axk_boot_reason_valid) {
        return AXK_HAL_BOOT_REASON_UNKNOWN;
    }
    return s_axk_boot_reason;
}

/**
 * @brief  获取 SDK 版本字符串（HAL 契约）。
 */
int axk_hal_boot_get_sdk_version(const char **ver)
{
    if (ver == NULL) {
        return -1;
    }
#ifdef LHAL_VERSION
    *ver = LHAL_VERSION;
#elif defined(PROJECT_SDK_VERSION)
    *ver = PROJECT_SDK_VERSION;
#else
    *ver = "unknown";
#endif
    return 0;
}
