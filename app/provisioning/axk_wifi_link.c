/**
 * @file      axk_wifi_link.c
 * @brief     Wi-Fi 连接状态机与断线重连胶水层
 * @author    Master-Yang
 * @date      2026-11-27
 * @version   2.0.0
 *
 * 状态迁移、尝试计数与提示音时机由 axk_wifi_fsm 负责；本文件只做三件事：
 *   1. 把 HAL 事件投递到状态机；
 *   2. 执行状态机要求的动作（连接、提示音、RTC 通知、状态发布）；
 *   3. 处理配网进入/退出与蓝牙配网钩子。
 *
 * 协议栈自动重连在启动时关闭，所有连接尝试由状态机显式发起，避免协议栈
 * 与应用同时重连产生 150 ms 级的断开事件风暴。
 */

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <FreeRTOS.h>
#include <queue.h>
#include <task.h>

#include "axk_wifi_fsm.h"
#include "axk_wifi_link.h"
#include "axk_config.h"
#include "axk_event.h"
#include "axk_hal_wifi.h"
#include "axk_pal/axk_pal_task.h"
#include "axk_rtc_audio.h"
#include "axk_rtc_main.h"
#include "kv.h"

/* 状态机任务：事件队列、栈与优先级见 core/api/axk_config.h */

/* 蓝牙配网钩子：默认全空，按纯网页配网/常规联网语义运行 */
static axk_wifi_link_hooks_t s_hooks;

/* WiFi 连接状态全局（OTA 指示等模块 extern 读取），事件回调内同步维护 */
uint8_t g_wifi_sta_is_connected = 0;

/* 状态机实例与任务 */
static axk_wifi_fsm_t s_fsm;
static QueueHandle_t  s_fsm_queue;
static TaskHandle_t   s_fsm_task;

/* 最近一次 GOT_IP 是否仍有效：配网收尾时据此决定直接回到 ONLINE 还是重连 */
static bool s_got_ip;

/* 蓝牙配网钩子当前状态，用于进入/退出时切换状态机 */
static bool s_ble_prov;

/* 状态切换日志：只在 state 或 attempt 变化时打印一行，便于联调核对 */
static int     s_logged_state = -1;
static uint8_t s_logged_attempt;

/* 配网期间 3 号“正在连接”提示的上次播放时刻，15 秒节流 */
static uint32_t s_conn_voice_tick;

static const char *const s_fsm_state_names[] = {
    "NO_CRED", "CONNECTING", "ONLINE", "LOST", "WAIT",
    "ATTEMPT", "GIVEUP", "PROV", "STOPPED"
};

/* hw.c：开机语音已触发标记 */
extern bool g_axk_boot_voice_done;

typedef struct {
    axk_wifi_fsm_event_t evt;
    uint32_t now_ms;
} wifi_fsm_msg_t;

static void axk_wifi_link_init(void);
static void axk_wifi_link_start(bool has_cred);
static void wifi_evt_cb(const axk_hal_wifi_evt_info_t *info, void *arg);

/**
 * @brief 读取蓝牙配网进行中标记：未注册钩子时恒为假。
 */
static bool link_prov_active(void)
{
    return s_hooks.prov_active != NULL && s_hooks.prov_active();
}

/**
 * @brief 读取当前是否有已保存的 SSID。
 */
static bool link_has_credentials(void)
{
    char ssid[AXK_HAL_WIFI_SSID_MAX_LEN] = {0};

    return ef_get_str(ssid_key, ssid, sizeof(ssid)) && ssid[0] != '\0';
}

const char *axk_hal_wifi_link_state_name(void)
{
    unsigned idx = (unsigned)s_fsm.state;

    if (idx >= sizeof(s_fsm_state_names) / sizeof(s_fsm_state_names[0])) {
        return "UNKNOWN";
    }
    return s_fsm_state_names[idx];
}

uint8_t axk_hal_wifi_link_attempt_count(void)
{
    return s_fsm.attempt;
}

/**
 * @brief 向状态机任务投递事件（非阻塞）。
 */
static void fsm_post(axk_wifi_fsm_event_t evt)
{
    wifi_fsm_msg_t msg;

    if (s_fsm_queue == NULL) {
        return;
    }
    msg.evt = evt;
    msg.now_ms = axk_task_get_tick_ms();
    (void)xQueueSend(s_fsm_queue, &msg, 0);
}

/**
 * @brief 发布状态文本事件（MCP 渲染）。
 */
void axk_wifi_link_publish_status(const char *text)
{
    axk_event_status_t ev = { text, false };

    axk_event_publish(AXK_EVENT_STATUS, &ev);
}

void axk_wifi_link_set_hooks(const axk_wifi_link_hooks_t *hooks)
{
    if (hooks != NULL) {
        s_hooks = *hooks;
    } else {
        memset(&s_hooks, 0, sizeof(s_hooks));
    }
}

/**
 * @brief 状态机动作：发起一次连接。
 */
static void fsm_connect(void *ctx)
{
    char ssid[AXK_HAL_WIFI_SSID_MAX_LEN] = {0};
    char pwd[64] = {0};
    int rc;

    (void)ctx;

    if (!ef_get_str(ssid_key, ssid, sizeof(ssid)) || ssid[0] == '\0') {
        fsm_post(AXK_WIFI_FSM_EVT_STOP);
        return;
    }
    if (ef_get_str(pwd_key, pwd, sizeof(pwd)) && pwd[0] != '\0') {
        rc = axk_hal_wifi_sta_connect(ssid, pwd);
    } else {
        rc = axk_hal_wifi_sta_connect(ssid, NULL);
    }
    if (rc != 0) {
        printf("[WIFI] connect failed, rc=%d\r\n", rc);
        /* 立即失败按一次尝试失败处理，让状态机继续退避重试 */
        fsm_post(AXK_WIFI_FSM_EVT_LINK_DOWN);
    }
}

/**
 * @brief 状态机动作：请求播放系统提示音。
 */
static void fsm_prompt(void *ctx, uint8_t index)
{
    (void)ctx;
    printf("[WIFI-FSM] prompt=%u\r\n", (unsigned)index);
    axk_audio_request_voic(index);
}

/**
 * @brief 状态机动作：通知 RTC 层链路断开。
 */
static void fsm_rtc_lost(void *ctx)
{
    (void)ctx;
    axk_rtc_wifi_lost();
    axk_audio_prompt_notify(AXK_AUDIO_PROMPT_DISCONNECTED);
}

/**
 * @brief 状态机动作：通知 RTC 层链路可用。
 */
static void fsm_rtc_ready(void *ctx)
{
    (void)ctx;
    axk_hal_wifi_sta_autoconnect(false);
    /* 配网成功钩子移到 GOT_IP 事件里直接调用：配网期间 FSM 处于 PROV，
     * 不会进入本函数；在这里调用会让 BLUFI 永远等不到接入成功。 */
#if AXK_BOOT_MIN_FREE_HEAP > 0
    /* 启动期堆余量告警：低于芯片档案阈值说明 Wi-Fi 任务创建窗口在回退 */
    {
        size_t min_free = xPortGetMinimumEverFreeHeapSize();

        if (min_free < AXK_BOOT_MIN_FREE_HEAP) {
            printf("[WIFI] warn: boot min free heap=%u < %u\r\n",
                   (unsigned)min_free, (unsigned)AXK_BOOT_MIN_FREE_HEAP);
        }
    }
#endif
    axk_rtc_wifi_ready();
}

/**
 * @brief 状态机动作：发布对外状态文本。
 */
static void fsm_status(void *ctx, axk_wifi_fsm_status_t status)
{
    (void)ctx;

    switch (status) {
    case AXK_WIFI_FSM_STATUS_LOST:
    case AXK_WIFI_FSM_STATUS_GIVEUP:
        axk_wifi_link_publish_status("WIFI_DISCONNECTED");
        break;
    case AXK_WIFI_FSM_STATUS_ONLINE:
        axk_wifi_link_publish_status("1.WiFi connect OK");
        break;
    default:
        break;
    }
}

/**
 * @brief 状态机动作：系统提示音是否在播/待播。
 */
static bool fsm_audio_busy(void *ctx)
{
    (void)ctx;
    return axk_audio_is_busy();
}

static const axk_wifi_fsm_ops_t s_fsm_ops = {
    .connect = fsm_connect,
    .prompt = fsm_prompt,
    .rtc_lost = fsm_rtc_lost,
    .rtc_ready = fsm_rtc_ready,
    .status = fsm_status,
    .audio_busy = fsm_audio_busy,
};

/**
 * @brief 状态机任务：投递事件、处理蓝牙配网钩子、推进时间。
 */
static void wifi_fsm_task(void *param)
{
    wifi_fsm_msg_t msg;

    (void)param;

    for (;;) {
        if (xQueueReceive(s_fsm_queue, &msg,
                          pdMS_TO_TICKS(AXK_WIFI_RETRY_STEP_MS)) == pdTRUE) {
            /* 一次排空：配网收尾会连续投递 PROV_EXIT 与 GOT_IP，先处理完
             * 再 tick，避免中间误发起一次连接。 */
            do {
                axk_wifi_fsm_event(&s_fsm, msg.evt, msg.now_ms);
            } while (xQueueReceive(s_fsm_queue, &msg, 0) == pdTRUE);
        }

        /* 蓝牙配网没有显式 pause/resume 调用，按钩子状态切换 */
        {
            bool prov = link_prov_active();

            if (prov && !s_ble_prov) {
                s_ble_prov = true;
                axk_audio_prompt_notify(AXK_AUDIO_PROMPT_PROV_ENTER);
                axk_wifi_fsm_event(&s_fsm, AXK_WIFI_FSM_EVT_PROV_ENTER,
                                   axk_task_get_tick_ms());
            } else if (!prov && s_ble_prov) {
                s_ble_prov = false;
                axk_wifi_fsm_set_credentials(&s_fsm, link_has_credentials());
                axk_wifi_fsm_set_link_up(&s_fsm, s_got_ip && g_wifi_sta_is_connected);
                axk_wifi_fsm_event(&s_fsm, AXK_WIFI_FSM_EVT_PROV_EXIT,
                                   axk_task_get_tick_ms());
            }
        }

        axk_wifi_fsm_tick(&s_fsm, axk_task_get_tick_ms());

        if ((int)s_fsm.state != s_logged_state || s_fsm.attempt != s_logged_attempt) {
            s_logged_state = (int)s_fsm.state;
            s_logged_attempt = s_fsm.attempt;
            if (s_logged_state >= 0 &&
                (unsigned)s_logged_state <
                    sizeof(s_fsm_state_names) / sizeof(s_fsm_state_names[0])) {
                printf("[WIFI-FSM] state=%s attempt=%u\r\n",
                       s_fsm_state_names[s_logged_state],
                       (unsigned)s_logged_attempt);
            }
        }
    }
}

/**
 * @brief 创建状态机任务（重复调用无副作用）。
 */
static void axk_wifi_link_init(void)
{
    if (s_fsm_task != NULL) {
        return;
    }
    axk_wifi_fsm_init(&s_fsm, &s_fsm_ops, NULL);
    s_fsm_queue = xQueueCreate(AXK_WIFI_FSM_QUEUE_LEN, sizeof(wifi_fsm_msg_t));
    if (s_fsm_queue == NULL) {
        printf("[WIFI] fsm queue create failed\r\n");
        return;
    }
    if (xTaskCreate(wifi_fsm_task, "wifi_fsm", AXK_TASK_WIFI_FSM_STACK, NULL,
                    AXK_TASK_WIFI_FSM_PRIO, &s_fsm_task) != pdPASS) {
        vQueueDelete(s_fsm_queue);
        s_fsm_queue = NULL;
        s_fsm_task = NULL;
        printf("[WIFI] fsm task create failed\r\n");
    }
}

/**
 * @brief 启动首次连接（上电或配网收尾）。
 */
static void axk_wifi_link_start(bool has_cred)
{
    axk_wifi_fsm_set_credentials(&s_fsm, has_cred);
    fsm_post(AXK_WIFI_FSM_EVT_START);
}

void axk_wifi_link_retry_reset(void)
{
    fsm_post(AXK_WIFI_FSM_EVT_RESET);
}

void axk_wifi_reconnect_pause(void)
{
    /* 配网是一次新的联网：重置提示音首次联网状态，配网后恢复 3/4/28 流程。 */
    axk_audio_prompt_notify(AXK_AUDIO_PROMPT_PROV_ENTER);
    fsm_post(AXK_WIFI_FSM_EVT_PROV_ENTER);
}

void axk_wifi_reconnect_resume(void)
{
    axk_wifi_fsm_set_credentials(&s_fsm, link_has_credentials());
    axk_wifi_fsm_set_link_up(&s_fsm, s_got_ip && g_wifi_sta_is_connected);
    fsm_post(AXK_WIFI_FSM_EVT_PROV_EXIT);
}

/**
 * @brief WiFi 事件回调（HAL）：只更新标记并向状态机投递事件。
 */
static void wifi_evt_cb(const axk_hal_wifi_evt_info_t *info, void *arg)
{
    (void)arg;

    switch (info->evt) {
    case AXK_HAL_WIFI_EVT_CONNECTING:
        /* 配网期间连接由手机侧触发（BLUFI 直接调 HAL），FSM 处于 PROV，
         * 不会走首次连接的 3 号提示；按 base 行为在这里补播，15 秒节流
         * 避免驱动重试时反复播报。 */
        if (link_prov_active() &&
            (s_conn_voice_tick == 0 ||
             (xTaskGetTickCount() - s_conn_voice_tick) > pdMS_TO_TICKS(15000))) {
            s_conn_voice_tick = xTaskGetTickCount();
            fsm_prompt(NULL, 3);
        }
        break;
    case AXK_HAL_WIFI_EVT_CONNECTED:
        g_wifi_sta_is_connected = 1;
        axk_wifi_link_publish_status("WiFi_CONNECTING");
        break;
    case AXK_HAL_WIFI_EVT_DISCONNECTED:
        g_wifi_sta_is_connected = 0;
        s_got_ip = false;
        /* 同步给提示音状态机：记录断开时刻，4/28 的重连门控依赖它。 */
        axk_audio_prompt_notify(AXK_AUDIO_PROMPT_DISCONNECTED);
        if (info->reason == AXK_HAL_WIFI_DISC_USER) {
            fsm_post(AXK_WIFI_FSM_EVT_USER_DISCONNECT);
        } else {
            fsm_post(AXK_WIFI_FSM_EVT_LINK_DOWN);
        }
        break;
    case AXK_HAL_WIFI_EVT_GOT_IP:
        g_wifi_sta_is_connected = 1;
        s_got_ip = true;
        /* 4 号“网络已连接，设备激活中”由提示音状态机在 GOT_IP 后判定。 */
        axk_audio_prompt_notify(AXK_AUDIO_PROMPT_GOT_IP);
        /* 配网期间 FSM 处于 PROV，GOT_IP 不会触发 ONLINE；BLUFI 的接入
         * 成功钩子必须在这里直接通知，否则只能等 120 秒超时退出。 */
        if (s_hooks.on_got_ip != NULL) {
            s_hooks.on_got_ip();
        }
        fsm_post(AXK_WIFI_FSM_EVT_GOT_IP);
        break;
    case AXK_HAL_WIFI_EVT_SCAN_DONE:
        if (s_hooks.on_scan_done != NULL) {
            s_hooks.on_scan_done();
        }
        break;
    default:
        break;
    }
}

void axk_wifi_provision_entry(void)
{
    char ssid[AXK_HAL_WIFI_SSID_MAX_LEN] = {0};   /* 33：32 字符网络名需完整读回 */
    bool has_cred;

    axk_wifi_link_init();
    has_cred = ef_get_str(ssid_key, ssid, sizeof(ssid)) && ssid[0] != '\0';

    if (has_cred) {
        /* 8 号被 OTA 门控丢弃时保持未播，OTA 判定结束后在本入口补播。
         * “已恢复出厂”在重启前播，这里始终是普通上电提示 8。 */
        if (!g_axk_boot_voice_done) {
            if (axk_audio_try_set_sys_voic_index(8)) {
                g_axk_boot_voice_done = true;
            }
        }
        axk_audio_set_sys_voic_index(5);
        /* 开机的两段提示音播完再启动联网：联网初始化期间射频与协议栈负载高，
         * 与提示音音频流重叠会使语音模块播放通路中断。 */
        while (g_axk_sys_voic_playing) {
            vTaskDelay(pdMS_TO_TICKS(100));
        }
        axk_hal_wifi_init(wifi_evt_cb, NULL);
        axk_hal_wifi_sta_autoconnect(false);
        axk_wifi_link_start(true);
    } else {
        /* 无已存网络（出厂状态）：先播开机提示 8，
         * 再播 index 2（"你可以用你好小安+开始配网来配置 WiFi"）。
         * 只初始化 WiFi，不自动进入配网；配网由语音命令词或控制台触发。
         * index 8 会关闭 ASR，index 2 播完会重新使能 ASR。 */
        if (!g_axk_boot_voice_done) {
            if (axk_audio_try_set_sys_voic_index(8)) {
                g_axk_boot_voice_done = true;
            }
        }
        axk_audio_set_sys_voic_index(2);
        while (g_axk_sys_voic_playing) {
            vTaskDelay(pdMS_TO_TICKS(100));
        }
        axk_hal_wifi_init(wifi_evt_cb, NULL);
        axk_hal_wifi_sta_autoconnect(false);
        axk_wifi_link_start(false);
    }
}
