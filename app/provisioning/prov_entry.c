/**
 * @file      prov_entry.c
 * @brief     配网入口（应用层唯一入口）。
 * @author    Master-Yang
 * @date      2026-09-27
 * @version   1.0.0
 *
 * 配网方式与触发路径解耦：语音命令词、云端下发的同一句指令、开机无已存网络
 * 三条路径都经由本入口进入配网。当前实现为网页配网（设备起热点与配网页，
 * 用户在手机浏览器里完成配置）；实现不具备热点能力的芯片回退到 BLE 配网。
 * 与 BLE 模块同层，故本文件包含其接口以完成回退。
 */

#include <stdbool.h>
#include <stdio.h>   /* printf：本文件直接用；不显式包含时 bl602 构建报隐式声明（-Werror） */

#include <FreeRTOS.h>
#include <task.h>

#include "axk_rtc_asr.h"   /* enbleBlufi：BLE 配网状态标记（回退路径使用） */
#include "axk_rtc_hw.h"     /* axk_rtc_delete_task：结束会话时回收其任务 */
#include "axk_rtc_main.h"
#include "axk_rtc_audio.h"
#include "axk_hal_wifi.h"   /* axk_hal_wifi_ap_supported：配网路径预判 */
#include "axk_config.h"
#include "blufi_main.h"
#include "ota.h"
#include "prov_entry.h"
#include "webprov.h"

int axk_prov_enter(void)
{
    /* OTA 独占：配网请求直接忽略，不启动热点、不断开当前 WiFi。 */
    if (axk_ota_is_busy() || axk_ota_is_exclusive()) {
        printf("[PROV] OTA in progress, ignore provisioning\r\n");
        return -1;
    }

    /* 进入配网是用户新动作：取消待播的激活提示，配网提示音优先 */
    axk_audio_prompt_notify(AXK_AUDIO_PROMPT_CANCEL);
    /* 正在播的那条也要打断：只取消待播时，"正在联网"会播完才轮到 20 号 */
    axk_audio_stop_sys_voic();

#if AXK_PROV_BLE_FALLBACK
    /* 本芯片不具备热点能力：直接进入 BLE 配网，不再执行网页配网的断网与预扫描。
     * 20 号提示音在这里补播（网页配网路径由 webprov 起热点前播放）。 */
    if (!axk_hal_wifi_ap_supported()) {
        axk_audio_set_sys_voic_index(20);
        enbleBlufi = true;
        if (axk_blufi_start() != 0) {
            enbleBlufi = false;
            printf("[PROV] BLE start failed\r\n");
            axk_audio_set_sys_voic_index(27);
            return AXK_WEBPROV_ERR_AP_START;
        }
        return 0;
    }
#endif

    int ret = axk_webprov_start();

    if (ret == AXK_WEBPROV_ERR_ALREADY_ACTIVE) {
        /* 已在配网中：同一句指令会经离线与云端两条识别路径先后到达，
         * 第二次是幂等返回、本次未做任何切换，因此不能再播一次提示音，
         * 否则用户会听到"配网模式"连播两遍。 */
        return 0;
    }
    if (ret == AXK_WEBPROV_ERR_SESSION_ACTIVE) {
        /* 命令词可能在会话进行中到达：先结束会话，等它真正退出后再进入配网。
         * 会话退出不是即时的：主循环轮询 + 退下语音（约 2 s），
         * 固定短延时重试必然失败，故按有界等待。
         * 先按静默退出：配网提示音要紧接其后，不能先播 2 秒的"我退下了"。
         * 等待上限留足：会话若卡在"等连接"（无网时常见）也要能及时收到退出请求
         * 并让出射频，该路径的退出尾约 0.6 s。 */
        int i;

        axk_rtc_prov_exit();
        axk_rtc_stop();
        axk_rtc_delete_task();
        for (i = 0; i < 120 && axk_rtc_is_running(); i++) {
            vTaskDelay(pdMS_TO_TICKS(50));   /* 最多等 6 s */
        }
        if (axk_rtc_is_running()) {
            printf("[PROV] session did not exit in time\r\n");
            /* 用户主动要求配网却没进去：必须给反馈，否则表现为"说了没反应"。
             * 27 号 = "联网失败，请处理"（该角色无此音频时
             * 芯片表内退化为"联网失败"）。 */
            axk_audio_set_sys_voic_index(27);
            return AXK_WEBPROV_ERR_SESSION_ACTIVE;
        }
        ret = axk_webprov_start();
        if (ret == AXK_WEBPROV_ERR_ALREADY_ACTIVE) {
            return 0;   /* 等待期间已被另一条识别路径起过：不重复播报 */
        }
    }
#if AXK_PROV_BLE_FALLBACK
    if (ret == AXK_WEBPROV_ERR_UNSUPPORTED) {
        /* 该芯片未提供热点能力：退回 BLE 配网，保证本芯片仍可配网。
         * 回退失败时必须回滚标记，否则设备会停在"配网中"：不理唤醒词、也不自动重连。 */
        enbleBlufi = true;
        if (axk_blufi_start() != 0) {
            enbleBlufi = false;
            printf("[PROV] BLE fallback failed\r\n");
            axk_audio_set_sys_voic_index(27);   /* 用户要求配网但未能进入：出声提示 */
            return AXK_WEBPROV_ERR_AP_START;
        }
        /* 20 号已在发起切换时播过（webprov 起热点前先出声），此处不再重复 */
        return 0;
    }
#endif
    if (ret != 0) {
        printf("[PROV] enter provisioning failed: %d\r\n", ret);
        axk_audio_set_sys_voic_index(27);   /* 同上：失败必须让用户听到 */
        return ret;
    }
    /* 20 号由 webprov 在发起切换时播出（先出声再等切换），此处不再重复 */
    return 0;
}

int axk_prov_stop(void)
{
    int ret = 0;

    if (axk_webprov_is_active()) {
        ret = axk_webprov_stop();
    }
#if AXK_PROV_BLE_FALLBACK
    if (axk_blufi_is_active()) {
        axk_blufi_stop();
    }
#endif
    return ret;
}

bool axk_prov_is_active(void)
{
#if AXK_PROV_BLE_FALLBACK
    return axk_webprov_is_active() || axk_blufi_is_active();
#else
    return axk_webprov_is_active();
#endif
}

bool axk_prov_blocks_connect(void)
{
    /* 网页配网成功后的热点保留期只用于页面展示，联网已经恢复 */
    if (axk_webprov_is_active() && !axk_webprov_success_hold()) {
        return true;
    }
#if AXK_PROV_BLE_FALLBACK
    if (axk_blufi_is_active()) {
        return true;
    }
#endif
    return false;
}
