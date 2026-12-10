/**
 * @file    axk_rtc_volume.c
 * @brief   百度 RTC 统一音量控制模块实现。
 * @author  Master-Yang
 * @date    2026-07-21
 * @version 1.0.0
 *
 * 音量映射公式：hw_vol = pct * (MAX - MIN) / 100 + MIN
 * 所有音量变更都会持久化到 KV 存储（s_axk_volume_key + ai_volume_key）。
 */

#include <stdbool.h>
#include <stdio.h>

#include "axk_config.h"
#include <stdio.h>
#include <stdlib.h>
#include "axk_pal/axk_pal.h"
#include "axk_pal/axk_pal_audio.h"
#include "axk_pal/axk_pal_storage.h"

#include "axk_rtc_volume.h"
#include "axk_rtc_volume_internal.h"
#include "axk_rtc_audio.h"
#include "axk_rtc_client.h"

/* 音量步进取值见 core/api/axk_config.h（AXK_VOLUME_STEP_PCT） */

/* KV 存储键名：字符串百分比。旧键 axk_vol 是 1 字节 blob，
 * 字符串读取会把 50(0x32) 误读成 "2"，故换新键，旧键忽略。 */
static const char *s_axk_volume_key = AXK_VOLUME_KV_KEY;
static uint8_t s_axk_volume_pct = 76;  /* 持久化百分比，从 flash 初始化 */

// 使用线性映射将百分比（0-100）转换为语音器件硬件等级（5-31）。
axk_vb_volume_t axk_pct_to_vb(axk_pct_volume_t pct) {
    uint8_t p = pct.pct;
    if (p > 100) p = 100;
    uint8_t level = (uint8_t)((uint16_t)p * (AXK_VB6824_VOL_MAX - AXK_VB6824_VOL_MIN) / 100
                              + AXK_VB6824_VOL_MIN);
    return AXK_VB(level);
}

// 使用线性映射将语音器件硬件等级（5-31）转换为百分比（0-100）。
axk_pct_volume_t axk_vb_to_pct(axk_vb_volume_t vol) {
    uint8_t lvl = vol.level;
    if (lvl < AXK_VB6824_VOL_MIN) lvl = AXK_VB6824_VOL_MIN;
    if (lvl > AXK_VB6824_VOL_MAX) lvl = AXK_VB6824_VOL_MAX;
    uint8_t pct = (uint8_t)((uint16_t)(lvl - AXK_VB6824_VOL_MIN) * 100
                            / (AXK_VB6824_VOL_MAX - AXK_VB6824_VOL_MIN));
    return AXK_PCT(pct);
}

// 按百分比设置音量，持久化到 flash 并立即应用到硬件。
void axk_volume_set(axk_pct_volume_t pct)
{
    uint8_t p = pct.pct;
    if (p > 100) p = 100;

    axk_vb_volume_t vb_vol = axk_pct_to_vb(AXK_PCT(p));

    /* Flash 持久化：用字符串键值（与 WiFi/OTA 版本同一通道），
     * EasyFlash 的 1 字节 blob 在本平台重启后读不回来。 */
    char val[4];
    snprintf(val, sizeof(val), "%u", (unsigned)p);
    if (axk_pal_kv_set_str(s_axk_volume_key, val) != 0) {
        printf("[VOL] warn: kv set failed pct=%d\r\n", p);
    }
    s_axk_volume_pct = p;

    /* 主音量已更新；若当前有系统提示音或云端 TTS 在播，暂存硬件音量，
     * 等当前音频结束、下一句回复开始前应用，避免切换 PA 造成播报卡顿。 */
    if (axk_audio_is_busy() || axk_client_is_tts_active()) {
        printf("[VOL] deferred pct=%d vb=%d\r\n", p, vb_vol.level);
        axk_audio_request_volume(vb_vol.level);
    } else {
        /* 通过 UART 下发音量命令，始终立即生效 */
        printf("[VOL] set pct=%d vb=%d ts=%lu\r\n",
               p, vb_vol.level, (unsigned long)axk_task_get_tick_ms());
        axk_pal_audio_set_volume(vb_vol);
        printf("[VOL] hw-done\r\n");
    }
}

// 从 flash 获取当前音量百分比。
axk_pct_volume_t axk_volume_get_pct(void)
{
    return AXK_PCT(s_axk_volume_pct);
}

// 按步进（10%）增大音量，上限 100%。
void axk_volume_up(void)
{
    axk_pct_volume_t cur_pct = axk_volume_get_pct();
    uint8_t new_pct = cur_pct.pct + AXK_VOLUME_STEP_PCT;
    if (new_pct > 100) new_pct = 100;
    axk_volume_set(AXK_PCT(new_pct));
    printf("[VOLUME] up: %d%% -> %d%%\r\n", cur_pct.pct, new_pct);
}

// 按步进（10%）减小音量，下限 0%。
void axk_volume_down(void)
{
    int cur = axk_volume_get_pct().pct;
    int new_pct = cur - AXK_VOLUME_STEP_PCT;
    if (new_pct < 0) new_pct = 0;
    axk_volume_set(AXK_PCT((uint8_t)new_pct));
    printf("[VOLUME] down: %d%% -> %d%%\r\n", cur, new_pct);
}

// 开机时从 flash 恢复音量并应用到硬件。
void axk_volume_apply(void)
{
    uint8_t pct = 70;  /* 默认百分比——恢复出厂后默认 70 音量 */
    char val[8] = {0};

    /* 音量以字符串持久化（与 WiFi/OTA 版本同一通道）；EasyFlash 的
     * 1 字节 blob 在本平台重启后读不回来。 */
    if (axk_pal_kv_get_str(s_axk_volume_key, val, sizeof(val)) == 0) {
        long kv = strtol(val, NULL, 10);
        if (kv >= 0 && kv <= 100) {
            pct = (uint8_t)kv;
            printf("[VOL] boot: flash vol pct=%d\r\n", pct);
        } else {
            printf("[VOL] boot: invalid flash vol '%s', use default=%d\r\n",
                   val, pct);
        }
    } else {
        printf("[VOL] boot: no flash vol, use default=%d\r\n", pct);
    }

    if (pct > 100) pct = 70;

    /* Flash 直接存储百分比（无 pct→level 截断误差） */
    s_axk_volume_pct = pct;
    axk_vb_volume_t vb_vol = axk_pct_to_vb(AXK_PCT(pct));

    axk_pal_audio_set_volume(vb_vol);
    printf("[VOL] boot: hw-done pct=%d vb=%d\r\n", pct, vb_vol.level);
}

// 按整数百分比设置音量，并进行边界钳制。
void axk_volume_set_int(int pct)
{
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    axk_volume_set(AXK_PCT((uint8_t)pct));
}

// 获取当前音量（整数百分比）。
int axk_volume_get_pct_int(void)
{
    return (int)axk_volume_get_pct().pct;
}
