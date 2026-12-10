/**
 * @file      axk_pal_wdt.c
 * @brief     BL616CL 看门狗 PAL 实现。
 * @author    Master-Yang
 * @date      2026-09-11
 * @version   1.0.0
 *
 * 看门狗计数时钟 = 时钟源 / (分频值 + 1)。此处选择 32kHz 时钟源并配置
 * 32 分频，得到 1kHz 计数频率（若时钟源为 32.768kHz 则约 1.024kHz，
 * 对超时的影响不超过 2.4%），使比较值单位等于毫秒，
 * 即接口的"传入毫秒超时"语义。
 */

#include "bflb_wdg.h"

#include "axk_pal/axk_pal_wdt.h"

/* 32kHz / 32 = 1kHz，比较值单位即毫秒 */
#define AXK_WDT_CLOCK_DIV_1KHZ 31
/* 比较值位宽 16 位 */
#define AXK_WDT_TIMEOUT_MAX_MS 65535U

/* 看门狗设备句柄（首次初始化时获取） */
static struct bflb_device_s *s_wdt_dev;

// 喂狗，防止系统复位。
void axk_pal_wdt_feed(void)
{
    if (s_wdt_dev != NULL) {
        bflb_wdg_reset_countervalue(s_wdt_dev);
    }
}

// coredump 打印期间续命：正式版看门狗仍是 5 s，只在异常 dump 路径
// 每打印 1 KB 喂一次，使崩溃任务栈和片上回溯能完整输出。
void coredump_wdt_feed(void)
{
    axk_pal_wdt_feed();
}

// 初始化硬件看门狗定时器，超时时间单位为毫秒。
int axk_pal_wdt_init(uint32_t timeout_ms)
{
    struct bflb_wdg_config_s cfg;

    if (timeout_ms == 0 || timeout_ms > AXK_WDT_TIMEOUT_MAX_MS) {
        return -1;
    }

    s_wdt_dev = bflb_device_get_by_name("watchdog0");
    if (s_wdt_dev == NULL) {
        return -1;
    }

    cfg.clock_source = WDG_CLKSRC_32K;
    cfg.clock_div = AXK_WDT_CLOCK_DIV_1KHZ;
    cfg.comp_val = (uint16_t)timeout_ms;
    cfg.mode = WDG_MODE_RESET;

    bflb_wdg_init(s_wdt_dev, &cfg);
    bflb_wdg_start(s_wdt_dev);
    return 0;
}
