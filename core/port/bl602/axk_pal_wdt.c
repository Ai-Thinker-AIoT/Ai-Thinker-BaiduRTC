/**
 * @file      axk_pal_wdt.c
 * @brief     BL602 看门狗定时器 PAL 实现。
 * @author    Master-Yang
 * @date      2026-07-21
 * @version   1.0.0
 */

#include <bl_wdt.h>

#include "axk_pal/axk_pal_wdt.h"

// 喂狗，防止系统复位。
void axk_pal_wdt_feed(void)
{
    bl_wdt_feed();
}

// 初始化硬件看门狗定时器。
int axk_pal_wdt_init(uint32_t timeout_ms)
{
    return bl_wdt_init((int)timeout_ms);
}
