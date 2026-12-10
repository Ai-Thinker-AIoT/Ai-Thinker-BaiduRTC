/**
 * @file      ota.c
 * @brief     OTA 编排实现
 * @author    Master-Yang
 * @date      2026-08-28
 * @version   1.0.0
 *
 * OTA 任务函数（http_ota_task / uart_ota_task）由预编译 OTA 库或芯片层实现
 * 提供；本模块负责任务创建、LED 指示、状态上报与 ABI 全局。
 */

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <FreeRTOS.h>
#include <task.h>

#include "axk_config.h"
#include "ota.h"
#include "axk_event.h"
#include "axk_pal/axk_pal_gpio.h"
#include "axk_hal_voice.h"
#include "axk_hw_cfg.h"
#include "axk_rtc_cfg.h"
#include "axk_rtc_main.h"
#include "axk_rtc_audio.h"
#include "axk_rtc_hw.h"
#include "axk_rtc_client.h"
#include "prov_entry.h"

/* 预编译 OTA 库提供 */
extern void http_ota_task(void *param);
extern void uart_ota_task(void *param);
extern int8_t read_ota_status(void);
extern void clear_ota_status(void);
extern bool ota_running;

/* ABI：预编译库引用，勿改名 */
TaskHandle_t wifi_module_ota_task_handle = NULL;
TaskHandle_t vb6824_module_ota_task_handle = NULL;

/* 联网 OTA 查询冷却：记录上次创建查询任务的时间，窗口内不再查平台。 */
static TickType_t s_ota_check_last_tick;
static bool s_ota_check_valid;
static bool s_ota_skip_logged;

bool axk_ota_is_busy(void)
{
    /* ota_running 覆盖 7014 串口升级、网络 OTA 与 VB6824 升级；
     * 任务句柄只覆盖后两者的任务创建阶段。离线命令、配网、RTC 建连
     * 在任一升级期间都必须让位。 */
    return ota_running ||
           (wifi_module_ota_task_handle != NULL) ||
           (vb6824_module_ota_task_handle != NULL);
}

/* OTA 独占状态：由 7014 本地 OTA 与 616CL 网络 OTA 共用。
 * PENDING/ACTIVE/FAIL 期间普通业务全部让位；22/23/24 提示音与 OTA 进度除外。 */
static volatile axk_ota_state_t s_ota_state = AXK_OTA_STATE_IDLE;

axk_ota_state_t axk_ota_get_state(void)
{
    return s_ota_state;
}

bool axk_ota_is_exclusive(void)
{
    axk_ota_state_t st = s_ota_state;

    return (st == AXK_OTA_STATE_PENDING) ||
           (st == AXK_OTA_STATE_ACTIVE) ||
           (st == AXK_OTA_STATE_FAIL);
}

bool axk_ota_is_pending_or_active(void)
{
    axk_ota_state_t st = s_ota_state;

    return (st == AXK_OTA_STATE_PENDING) || (st == AXK_OTA_STATE_ACTIVE);
}

/**
 * @brief 进入 OTA 独占：先关普通提示音，再停云端/会话/配网。
 *
 * 会话按静默退出处理，避免 OTA 22 提示音前先播“我退下了”。
 */
void axk_ota_enter_exclusive(axk_ota_state_t state)
{
    bool was_exclusive = axk_ota_is_exclusive();
    int i;

    if (!was_exclusive) {
        s_ota_state = state;
        printf("[OTA] exclusive enter state=%d\r\n", (int)state);

        /* 先设门控：8/4/7/28/29 等普通提示立即失效，22/23/24 仍放行。 */
        axk_audio_set_ota_suspend(1);
        /* OTA 提示音正在播时不要打断；其余提示音立即停。 */
        if (g_axk_sys_voic_playing != AXK_OTA_VOICE_UPDATING &&
            g_axk_sys_voic_playing != AXK_OTA_VOICE_OK &&
            g_axk_sys_voic_playing != AXK_OTA_VOICE_FAIL) {
            axk_audio_stop_sys_voic();
        }

        /* 云端 TTS 与本地播放先停，避免与 OTA 提示音抢音频通路。 */
        axk_client_stop_play();
        axk_client_discard_tts();

        if (axk_rtc_is_running()) {
            axk_rtc_prov_exit();       /* 静默退出，不播“我退下了” */
            axk_rtc_stop();
            axk_rtc_delete_task();
            for (i = 0; i < 120 && axk_rtc_is_running(); i++) {
                vTaskDelay(pdMS_TO_TICKS(50));   /* 最多等 6 s */
            }
            if (axk_rtc_is_running()) {
                printf("[OTA] warn: RTC session did not exit in time\r\n");
            }
        }

        /* 会话退出后再次清播放，覆盖退出尾残留。 */
        axk_client_stop_play();
        axk_client_discard_tts();

        /* 配网/热点/BLE 配网一并让位。 */
        (void)axk_prov_stop();
    } else if ((int)state > (int)s_ota_state) {
        s_ota_state = state;
    }
}

/**
 * @brief 退出 OTA 独占：成功/失败/放弃后恢复普通提示音门控。
 *
 * 23/24 提示音由调用方在退出前播完。
 */
void axk_ota_exit_exclusive(axk_ota_state_t state)
{
    bool was_exclusive = (s_ota_state != AXK_OTA_STATE_IDLE);

    s_ota_state = state;
    axk_audio_set_ota_suspend(0);
    if (was_exclusive || state != AXK_OTA_STATE_IDLE) {
        printf("[OTA] exclusive exit state=%d\r\n", (int)state);
    }
}

/**
 * @brief 上电尽早判定 7014 本地包：有效时进入 PENDING，上电提示被门控压掉。
 */
void axk_ota_boot_check(void)
{
    if (!axk_hal_voice_ota_pending()) {
        return;
    }

    printf("[OTA] 7014 local package pending, boot prompts suppressed\r\n");
    /* 本次启动由 OTA 接管：即使后续失败也不再补播 8，只保留 OTA 提示音。 */
    g_axk_boot_voice_done = true;
    axk_ota_enter_exclusive(AXK_OTA_STATE_PENDING);
}

/* 固件版本信息（ABI：预编译库引用，布局不可变） */
static char s_product_name[32] = {PRODUCT_NAME};
const version_info_t version_info = {
    .fw_version = FW_VERSION,
    .hw_version = HW_VERSION,
    .product = s_product_name
};

/* OTA 设备信息 */
ota_device_info_t g_axk_ota_device_info;

#ifdef AXK_USE_PRIVATE_LIBS
extern const ota_device_info_t *axk_ota_platform_info(void);
#endif

const ota_device_info_t *axk_ota_device_info_get(void)
{
#ifdef AXK_USE_PRIVATE_LIBS
    return axk_ota_platform_info();
#else
    static const ota_device_info_t empty = { "", 0, "", "" };
    return &empty;
#endif
}

/**
 * @brief 发布状态文本事件。
 */
static void publish_status(const char *text)
{
    axk_event_status_t ev = { text };
    axk_event_publish(AXK_EVENT_STATUS, &ev);
}

/**
 * @brief 查询冷却窗口是否仍然有效。
 */
static bool ota_check_in_cooldown(void)
{
    if (!s_ota_check_valid || AXK_OTA_CHECK_COOLDOWN_MS == 0) {
        return false;
    }
    return (xTaskGetTickCount() - s_ota_check_last_tick) <
           pdMS_TO_TICKS(AXK_OTA_CHECK_COOLDOWN_MS);
}

/**
 * @brief 创建一次联网 OTA 查询任务；成功后才开始计算冷却窗口。
 */
static bool ota_start_wifi_task(void)
{
    if (wifi_module_ota_task_handle != NULL) {
        return true;
    }
    if (xTaskCreate(http_ota_task, (char *)"http_ota_task",
                    AXK_TASK_WIFI_OTA_STACK, NULL, 14,
                    &wifi_module_ota_task_handle) != pdPASS) {
        wifi_module_ota_task_handle = NULL;
        return false;
    }
    s_ota_check_last_tick = xTaskGetTickCount();
    s_ota_check_valid = true;
    s_ota_skip_logged = false;
    return true;
}

/**
 * @brief 按需创建 WiFi 固件 OTA 任务（受冷却窗口约束）。
 */
void axk_start_wifi_ota_task_if_needed(void)
{
    if (wifi_module_ota_task_handle != NULL) {
        return;
    }
    /* 本地 7014/语音模组 OTA 优先：独占期间不发起联网 OTA 查询，避免抢
     * 网络、堆与音频通路。网络 OTA 自身处于 ACTIVE 时同样不重复创建。 */
    if (axk_ota_is_pending_or_active()) {
        printf("[OTA] local OTA active, skip network check\r\n");
        return;
    }
    if (ota_check_in_cooldown()) {
        if (!s_ota_skip_logged) {
            printf("[OTA] check skipped (cooldown)\r\n");
            s_ota_skip_logged = true;
        }
        return;
    }
    (void)ota_start_wifi_task();
}

/**
 * @brief 立即创建 WiFi 固件 OTA 任务，绕过冷却窗口。
 */
void axk_ota_check_now(void)
{
    (void)ota_start_wifi_task();
}

/**
 * @brief 按需创建语音模组 OTA 任务。
 */
void axk_start_vb6824_ota_task_if_needed(void)
{
    if (vb6824_module_ota_task_handle == NULL) {
        if (xTaskCreate(uart_ota_task, (char *)"uart_ota_task", 1024,
                        NULL, 15, &vb6824_module_ota_task_handle) != pdPASS) {
            vb6824_module_ota_task_handle = NULL;
            /* 任务没建起来：释放上电 PENDING 的门控，避免普通提示永久被压。 */
            axk_ota_exit_exclusive(AXK_OTA_STATE_IDLE);
        }
    }
}

/**
 * @brief OTA LED 指示任务：分阶段检测并闪烁。
 */
static void ota_led_blink_task(void *param)
{
    int state = 0;
    bool was_running = false;

    (void)param;
    /* OTA 期间（含语音模组串口升级与联网升级）状态灯闪烁；非 OTA 期间
     * 不再周期性写 0，否则会把“打开灯光”刚点亮的常亮状态在 100 ms 内熄灭，
     * 表现为灯只闪一下。OTA 结束只关一次，随后把引脚交还给灯光命令。 */
    for (;;) {
        bool task_active = (wifi_module_ota_task_handle != NULL) ||
                           (vb6824_module_ota_task_handle != NULL) ||
                           ota_running;
        axk_ota_state_t st = axk_ota_get_state();

        /* 联网 OTA 真正开始（ota_running）时进入 ACTIVE；7014 本地包
         * 已在上电阶段进入 PENDING。 */
        if (ota_running && st != AXK_OTA_STATE_ACTIVE &&
            st != AXK_OTA_STATE_DONE && st != AXK_OTA_STATE_FAIL) {
            axk_ota_enter_exclusive(AXK_OTA_STATE_ACTIVE);
            st = axk_ota_get_state();
        }

        /* 联网 OTA 查询任务结束且没有更新：从 ACTIVE 回到 IDLE。
         * PENDING 由 7014 OTA 任务显式收尾，不在这里提前清除。 */
        if (!task_active && st == AXK_OTA_STATE_ACTIVE) {
            axk_ota_exit_exclusive(AXK_OTA_STATE_IDLE);
            st = axk_ota_get_state();
        }

        if (ota_running || st == AXK_OTA_STATE_PENDING ||
            st == AXK_OTA_STATE_ACTIVE || st == AXK_OTA_STATE_FAIL) {
            was_running = true;
            state = !state;
            axk_pal_gpio_set(AXK_HW_PIN_LED_STATUS, state);
            vTaskDelay(pdMS_TO_TICKS(200));
        } else {
            if (was_running) {
                was_running = false;
                axk_pal_gpio_set(AXK_HW_PIN_LED_STATUS, 0);
            }
            vTaskDelay(pdMS_TO_TICKS(100));
        }
    }
}

/**
 * @brief 创建 OTA LED 指示任务。
 */
void axk_ota_led_task_create(void)
{
    static TaskHandle_t s_ota_led_task = NULL;

    if (s_ota_led_task != NULL) {
        return;
    }
    (void)axk_pal_gpio_init(AXK_HW_PIN_LED_STATUS, AXK_GPIO_DIR_OUTPUT);
    xTaskCreate(ota_led_blink_task, (char *)"ota_led", 256, NULL, 14,
                &s_ota_led_task);
}

/**
 * @brief 更新 version_info 的产品名。
 */
void axk_ota_set_product_name(const char *name)
{
    if (name == NULL) {
        return;
    }
    snprintf(s_product_name, sizeof(s_product_name), "%s", name);
}

/**
 * @brief 检查并上报上次 OTA 状态。
 */
void axk_check_and_report_ota_status(void)
{
    int8_t status = read_ota_status();

    switch (status) {
    case 1:
        publish_status("OTA_OK");
        axk_pal_gpio_set(AXK_HW_PIN_LED_STATUS, 0);
        break;
    case -1:
        publish_status("OTA_FAIL");
        axk_pal_gpio_set(AXK_HW_PIN_LED_STATUS, 0);
        break;
    default:
        break;
    }
    clear_ota_status();
}

/**
 * @brief 语音模组 OTA 检测回调。
 */
int axk_ota_voice_check_cb(const char *flash_version,
                           const char *vb6824_version)
{
    printf("[OTA] VB6824 detected: flash=%s, vb6824=%s\r\n",
           flash_version, vb6824_version);
    publish_status("OTA_UPDATING");
    ota_running = true;
    return 0;
}

/**
 * @brief 注册语音模块固件升级检测回调。
 */
void axk_ota_register_voice_cb(void)
{
    axk_hal_voice_set_ota_cb(axk_ota_voice_check_cb);
}
