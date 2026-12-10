/**
 * @file      at.c
 * @brief     AT 命令集实现（命令注册 / 请求-响应输出）
 * @author    Master-Yang
 * @date      2026-08-28
 * @version   1.0.0
 *
 * 职责：
 * - 将产品调试/产测命令挂载到系统 CLI 框架（UART 输入触发）；
 * - 命令请求-响应输出直接走 printf_at（协议通道，不受日志开关门控）；
 * - 语义事件（串口唤醒等）发布到事件总线，由 MCP 模块统一渲染。
 *
 * 分层纪律：
 * - 平台访问一律经 HAL 契约（boot/uart/wifi）与既有模块接口
 *   （crypto/volume/audio/vb6824/kv），不直接调用芯片 SDK 业务符号；
 * - CLI 框架（aos_cli_register_commands）视为平台中间件复用。
 *
 * 模块边界：
 * - 本模块承载调试/产测命令的注册与请求-响应输出（含工厂模式命令）；
 * - mcp-tool / mcp-responsive 属于 MCP 协议输入侧（工具注册/响应），
 *   由 MCP 协议模块提供，不在本模块。
 */

#include <stdio.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#include <FreeRTOS.h>
#include <task.h>
#include <cli.h>
#include <cJSON.h>

#include "axk_module.h"
#include "at.h"
#include "axk_pal/axk_pal_battery.h"
#include "axk_pal/axk_pal_platform_check.h"
#include "axk_pal/axk_pal_storage.h"
#include "axk_pal/axk_pal_task.h"
#include "axk_config.h"
#include "axk_hal_boot.h"
#include "axk_hal_wifi.h"
#include "axk_rtc_main.h"
#include "axk_rtc_crypto.h"
#include "axk_rtc_volume.h"
#include "axk_rtc_audio.h"
#include "axk_rtc_cfg.h"
#include "ota.h"
#include "axk_hal_voice.h"
#include "axk_pal/axk_pal_audio.h"
#include "kv.h"
#include "axk_event.h"
#include "axk_voice_cmd.h"
#include "prov_entry.h"
#include "webprov.h"

/* ABI：SDK console 输出（定义于 SDK debug.c，勿改名） */
extern int printf_at(const char *fmt, ...);

/* 日志开关（app_main 定义，log-enable 命令读写） */
extern uint8_t printf_enble;

/* OTA 任务句柄（app/ota 定义，ota-status 查询用） */
extern TaskHandle_t wifi_module_ota_task_handle;
extern TaskHandle_t vb6824_module_ota_task_handle;
/* 升级进行中标记（app/ota 定义，仅在真正写入固件期间为真） */
extern bool ota_running;

/* 状态消息格式（与 MCU 端协议约定一致，勿改动） */
#define CLI_MSG_ERROR "{\"role\":\"AI board\",\"msgType\":\"status\",\"data\":\"ERROR:%s\"}\r\n\r\n"
#define CLI_MSG_INFO  "{\"role\":\"AI board\",\"msgType\":\"status\",\"data\":\"%s\"}\r\n\r\n"

/* 百度 RTC 连接参数固定长度（平台规范，多一位或少一位均视为非法） */
#define BRTC_APPID_LEN   15
#define BRTC_LICENSE_LEN 32
#define BRTC_AK_LEN      26
#define BRTC_SK_LEN      32

/*==============================*
 *   system-info                 *
 *==============================*/
/**
 * @brief 查询系统信息。
 */
static void at_system_info(char *buf, int len, int argc, char **argv)
{
    (void)buf; (void)len; (void)argc; (void)argv;

    uint8_t mac[6];
    char mac_str[18] = {0};
    axk_hal_wifi_get_mac(mac);
    snprintf(mac_str, sizeof(mac_str), "%02x:%02x:%02x:%02x:%02x:%02x",
             mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);

    uint32_t uptime_sec = xTaskGetTickCount() / configTICK_RATE_HZ;
    size_t free_heap    = xPortGetFreeHeapSize();
    size_t min_free     = xPortGetMinimumEverFreeHeapSize();

    printf_at("{\"role\":\"AI board\",\"msgType\":\"system-info\","
              "\"data\":{"
              "\"fw_version\":\"%s\","
              "\"hw_version\":\"%s\","
              "\"product\":\"%s\","
              "\"mac\":\"%s\","
              "\"uptime_sec\":%lu,"
              "\"free_heap\":%lu,"
              "\"min_free_heap\":%lu"
              "},\"status\":\"OK\"}\r\n",
              version_info.fw_version,
              version_info.hw_version,
              version_info.product,
              mac_str,
              (unsigned long)uptime_sec,
              (unsigned long)free_heap,
              (unsigned long)min_free);
}

/*==============================*
 *   wifi-status                 *
 *==============================*/
/**
 * @brief 查询 WiFi 状态。
 */
static void at_wifi_status(char *buf, int len, int argc, char **argv)
{
    (void)buf; (void)len; (void)argc; (void)argv;

    char ssid[64] = "N/A";
    int  rssi = 0;
    char ip_str[32] = "0.0.0.0";

    ef_get_str(ssid_key, ssid, sizeof(ssid));
    axk_hal_wifi_get_rssi(&rssi);

    if (axk_hal_wifi_sta_is_connected()) {
        axk_hal_wifi_get_ip(ip_str, sizeof(ip_str));
    }

    printf_at("{\"role\":\"AI board\",\"msgType\":\"wifi-status\","
              "\"data\":{"
              "\"connected\":%s,"
              "\"ssid\":\"%s\","
              "\"rssi\":%d,"
              "\"ip\":\"%s\","
              "\"state\":\"%s\","
              "\"attempt\":%u"
              "},\"status\":\"OK\"}\r\n",
              axk_hal_wifi_sta_is_connected() ? "true" : "false",
              ssid, rssi, ip_str,
              axk_hal_wifi_link_state_name(),
              (unsigned)axk_hal_wifi_link_attempt_count());
}

/*==============================*
 *   reboot                      *
 *==============================*/
/**
 * @brief 重启设备。
 */
static void at_reboot(char *buf, int len, int argc, char **argv)
{
    (void)buf; (void)len; (void)argc; (void)argv;

    printf_at("{\"role\":\"AI board\",\"msgType\":\"reboot\","
              "\"data\":\"rebooting...\",\"status\":\"OK\"}\r\n");
    /* 复位前停麦，避免语音芯片持续上报影响下一次开机 */
    axk_pal_audio_record_stop();
    vTaskDelay(pdMS_TO_TICKS(500));
    axk_hal_boot_reset();
}

/*==============================*
 *   log-enable                  *
 *==============================*/
/**
 * @brief 开关调试日志（log-enable 0/1）。
 */
static void at_log_enable(char *buf, int len, int argc, char **argv)
{
    (void)buf; (void)len;

    /* printf_enble 只是输出门控字节，会话中切换本身不涉及资源重建。
     * 早期限制是为了规避高码率日志与音频抢 CPU/UART；现场需要抓 TTS/ASR
     * 时序时该限制会挡住问题复现，故放开。若出现音频卡死，再按
     * "仅非 TTS 期间允许开启"收窄。 */
    if (argc != 2) {
        printf_at(CLI_MSG_ERROR, "log_enble [0|1]");
        return;
    }

    if (strcmp(argv[1], "1") == 0) {
        printf_enble = 1;
    } else if (strcmp(argv[1], "0") == 0) {
        printf_enble = 0;
    } else {
        printf_at(CLI_MSG_ERROR, "log_enble [0|1]");
        return;
    }
    printf_at("{\"role\":\"AI board\",\"msgType\":\"log_enable\",\"data\":%s,\"status\":\"OK\"}\r\n",
              printf_enble ? "true" : "false");
    ef_set_u8(_printf_key, printf_enble);
}

/*==============================*
 *   play-tone                   *
 *==============================*/
/**
 * @brief 播放提示音（play-tone 1~29；9~19 为空槽）。
 */
static void at_play_tone(char *buf, int len, int argc, char **argv)
{
    (void)buf; (void)len;

    if (argc != 2) {
        printf_at("[ERROR]play_tone [1~29], 9~19 unavailable\r\n");
        return;
    }
    int index = atoi(argv[1]);
    if (index < 1 || index > 29) {
        printf_at("[ERROR]play_tone [1~29], 9~19 unavailable\r\n");
        return;
    }
    if (!axk_audio_is_voic_available(index)) {
        printf_at("[ERROR]play_tone %d unavailable\r\n", index);
        return;
    }
    /* 测试音播报：不改变 ASR 使能状态 */
    axk_audio_set_sys_voic_index_ex(index, 1);
    printf_at("{\"role\":\"AI board\",\"msgType\":\"play_tone\",\"data\":%d,\"status\":\"OK\"}\r\n\r\n",
              index);
}

/*==============================*
 *   baudrate-set                *
 *==============================*/
/**
 * @brief 设置串口波特率（baudrate-set，JSON 数据）。
 */
static void at_uart_baudrate(char *buf, int len, int argc, char **argv)
{
    (void)buf; (void)len;

    if (argc != 2) {
        printf_at(CLI_MSG_ERROR, "g_axk_uart_baudrate 9600~2000000");
        return;
    }

    cJSON *root = cJSON_Parse(argv[1]);
    if (root == NULL) {
        printf_at(CLI_MSG_ERROR, "conmand error");
        cJSON_Delete(root);
        return;
    }
    cJSON *data_item = cJSON_GetObjectItem(root, "data");
    if (data_item == NULL) {
        printf_at(CLI_MSG_ERROR, "conmand error");
        cJSON_Delete(root);
        return;
    }
    printf_at("{\"role\":\"AI board\",\"msgType\":\"g_axk_uart_baudrate\",\"data\":%d,\"status\":\"OK\"}\r\n",
              data_item->valueint);
    cJSON_Delete(root);
}

/*==============================*
 *   volume-set / volume-check   *
 *==============================*/
/**
 * @brief 设置音量（volume-set 0~100）。
 */
static void at_volume_set(char *buf, int len, int argc, char **argv)
{
    (void)buf; (void)len;

    if (argc < 2) {
        printf("usage: volume-set <0-100>\r\n");
        return;
    }
    int pct = atoi(argv[1]);
    if (pct < 0) {
        pct = 0;
    }
    if (pct > 100) {
        pct = 100;
    }

    axk_volume_set_int(pct);
    printf("volume-set: %d%%\r\n", pct);
    printf_at("{\"role\":\"AI board\",\"msgType\":\"volume\",\"data\":%d,\"status\":\"OK\"}\r\n\r\n", pct);
}

/**
 * @brief 查询当前音量（volume-check）。
 */
static void at_volume_check(char *buf, int len, int argc, char **argv)
{
    (void)buf; (void)len; (void)argc; (void)argv;

    int pct = axk_volume_get_pct_int();
    printf_at("{\"role\":\"AI board\",\"msgType\":\"volume\",\"data\":%d,\"status\":\"OK\"}\r\n\r\n", pct);
}

/*==============================*
 *   wake-up                     *
 *==============================*/
/**
 * @brief 控制 AI 唤醒（wake-up，JSON 数据）。
 */
static void at_ai_wake_up(char *buf, int len, int argc, char **argv)
{
    (void)buf; (void)len;

    if (argc != 2) {
        printf_at(CLI_MSG_ERROR, "wake-up <timer>");
        return;
    }

    char *result = pvPortMalloc(strlen(argv[1]) + 1);
    if (result == NULL) {
        printf_at(CLI_MSG_ERROR, "Failed to allocate memory");
        return;
    }
    strcpy(result, argv[1]);

    cJSON *root = cJSON_Parse(result);
    if (root == NULL) {
        printf_at(CLI_MSG_ERROR, "conmand error");
        vPortFree(result);
        return;
    }
    cJSON *role = cJSON_GetObjectItem(root, "role");
    if (role == NULL || strcmp(role->valuestring, "MCU") != 0) {
        printf_at(CLI_MSG_ERROR, "Invalid role");
        cJSON_Delete(root);
        vPortFree(result);
        return;
    }
    cJSON *msgType = cJSON_GetObjectItem(root, "msgType");
    if (msgType == NULL || strcmp(msgType->valuestring, "wake-up") != 0) {
        printf_at(CLI_MSG_ERROR, "Invalid msgType");
        cJSON_Delete(root);
        vPortFree(result);
        return;
    }
    cJSON *wake_up_item = cJSON_GetObjectItem(root, "wake-up");
    if (wake_up_item == NULL || wake_up_item->type != cJSON_Number) {
        printf_at(CLI_MSG_ERROR, "Invalid status");
        cJSON_Delete(root);
        vPortFree(result);
        return;
    }

    /* 发送唤醒信号 */
    axk_hal_voice_wake((uint8_t)wake_up_item->valueint);
    cJSON_Delete(root);
    vPortFree(result);
}

/*==============================*
 *   brtc-instance-set           *
 *   方式一: 设置实例参数         *
 *==============================*/
#if !AXK_USE_METHOD_2
/**
 * @brief 设置 BRTC 实例参数（方式一）。
 */
static void at_brtc_instance_set(char *buf, int len, int argc, char **argv)
{
    (void)buf; (void)len;

    if (argc != 3) {
        printf_at(CLI_MSG_ERROR, "brtc-instance-set <instance_id> <token>");
        return;
    }

    const char *inst_id = argv[1];
    const char *token   = argv[2];

    if (strlen(inst_id) == 0 || strlen(token) == 0) {
        printf_at(CLI_MSG_ERROR, "instance_id and token must not be empty");
        return;
    }

    axk_rtc_set_instance(inst_id, token);
    printf_at("{\"role\":\"AI board\",\"msgType\":\"brtc-instance\","
              "\"data\":{\"instance_id\":\"%s\",\"token\":\"%s\"},"
              "\"status\":\"OK\"}\r\n",
              inst_id, token);
    printf("[BAIDU-RTC-AT] Instance set, reconnect triggered\r\n");
}
#endif /* !AXK_USE_METHOD_2 */

/*==============================*
 *   brtc-appid-set              *
 *   设置百度 App ID             *
 *==============================*/
/**
 * @brief 设置百度 App ID（固定 15 位，写后回读校验）。
 */
static void at_brtc_appid_set(char *buf, int len, int argc, char **argv)
{
    (void)buf; (void)len;

    if (argc != 2) {
        printf_at(CLI_MSG_ERROR, "brtc-appid-set <app_id>");
        return;
    }
    if (strlen(argv[1]) != BRTC_APPID_LEN) {
        printf_at(CLI_MSG_ERROR, "APPID_LEN_INVALID(EXPECT_15)");
        return;
    }
    axk_crypto_save_encrypted(EF_KEY_BRTC_APPID_C, argv[1]);
    {
        char verify[64] = {0};
        axk_crypto_load_encrypted(EF_KEY_BRTC_APPID_C, verify, sizeof(verify));
        if (strcmp(verify, argv[1]) != 0) {
            memset(verify, 0, sizeof(verify));
            printf_at(CLI_MSG_ERROR, "APPID_WRITE_VERIFY_FAIL");
            return;
        }
        memset(verify, 0, sizeof(verify));
    }
    printf("[BAIDU-RTC] App ID set\r\n");
    printf_at(CLI_MSG_INFO, "BRTC_APPID_SET");
}

/*==============================*
 *   brtc-license-set            *
 *   设置授权密钥                *
 *==============================*/
/**
 * @brief 设置授权密钥（固定 32 位，写后回读校验）。
 */
static void at_brtc_license_set(char *buf, int len, int argc, char **argv)
{
    (void)buf; (void)len;

    if (argc != 2) {
        printf_at(CLI_MSG_ERROR, "brtc-license-set <license_key>");
        return;
    }
    if (strlen(argv[1]) != BRTC_LICENSE_LEN) {
        printf_at(CLI_MSG_ERROR, "LICENSE_LEN_INVALID(EXPECT_32)");
        return;
    }
    axk_crypto_save_encrypted(EF_KEY_BRTC_LICENSE_C, argv[1]);
    {
        char verify[64] = {0};
        axk_crypto_load_encrypted(EF_KEY_BRTC_LICENSE_C, verify, sizeof(verify));
        if (strcmp(verify, argv[1]) != 0) {
            memset(verify, 0, sizeof(verify));
            printf_at(CLI_MSG_ERROR, "LICENSE_WRITE_VERIFY_FAIL");
            return;
        }
        memset(verify, 0, sizeof(verify));
    }
    printf("[BAIDU-RTC] License set\r\n");
    printf_at(CLI_MSG_INFO, "BRTC_LICENSE_SET");
}

/*==============================*
 *   brtc-aksk-set               *
 *   设置 AK 和 SK               *
 *==============================*/
/**
 * @brief 设置 AK 和 SK（固定 26/32 位，写后回读校验）。
 */
static void at_brtc_aksk_set(char *buf, int len, int argc, char **argv)
{
    (void)buf; (void)len;

    if (argc != 3) {
        printf_at(CLI_MSG_ERROR, "brtc-aksk-set <ak> <sk>");
        return;
    }
    if (strlen(argv[1]) != BRTC_AK_LEN) {
        printf_at(CLI_MSG_ERROR, "AK_LEN_INVALID(EXPECT_26)");
        return;
    }
    if (strlen(argv[2]) != BRTC_SK_LEN) {
        printf_at(CLI_MSG_ERROR, "SK_LEN_INVALID(EXPECT_32)");
        return;
    }
    axk_crypto_save_encrypted(EF_KEY_BRTC_AK_C, argv[1]);
    axk_crypto_save_encrypted(EF_KEY_BRTC_SK_C, argv[2]);
    {
        char verify[64] = {0};
        axk_crypto_load_encrypted(EF_KEY_BRTC_AK_C, verify, sizeof(verify));
        if (strcmp(verify, argv[1]) != 0) {
            memset(verify, 0, sizeof(verify));
            printf_at(CLI_MSG_ERROR, "AK_WRITE_VERIFY_FAIL");
            return;
        }
        memset(verify, 0, sizeof(verify));
        axk_crypto_load_encrypted(EF_KEY_BRTC_SK_C, verify, sizeof(verify));
        if (strcmp(verify, argv[2]) != 0) {
            memset(verify, 0, sizeof(verify));
            printf_at(CLI_MSG_ERROR, "SK_WRITE_VERIFY_FAIL");
            return;
        }
        memset(verify, 0, sizeof(verify));
    }
    printf("[BAIDU-RTC] AK/SK set\r\n");
    printf_at(CLI_MSG_INFO, "BRTC_AKSK_SET");
}

/*==============================*
 *   brtc-config-get             *
 *   查询参数是否已设置          *
 *==============================*/
/**
 * @brief 查询 BRTC 连接参数（返回 AES-256 合并密文，不回显明文）。
 */
static void at_brtc_config_get(char *buf, int len, int argc, char **argv)
{
    (void)buf; (void)len; (void)argc; (void)argv;

    char appid[64] = {0}, lic[64] = {0}, ak[64] = {0}, sk[64] = {0};
    axk_crypto_load_encrypted(EF_KEY_BRTC_APPID_C, appid, sizeof(appid));
    axk_crypto_load_encrypted(EF_KEY_BRTC_LICENSE_C, lic, sizeof(lic));
    axk_crypto_load_encrypted(EF_KEY_BRTC_AK_C, ak, sizeof(ak));
    axk_crypto_load_encrypted(EF_KEY_BRTC_SK_C, sk, sizeof(sk));

    {
        char json[192] = {0};
        char ct[512] = "";
        int n = snprintf(json, sizeof(json),
                         "{\"appid\":\"%s\",\"license\":\"%s\",\"ak\":\"%s\",\"sk\":\"%s\"}",
                         appid, lic, ak, sk);
        if (n > 0 && n < (int)sizeof(json)) {
            axk_crypto_aes_ecb_encrypt_hex(json, ct, sizeof(ct));
        }
        printf_at("{\"ciphertext\":\"%s\"}\r\n", ct);
        memset(json, 0, sizeof(json));
    }
    /* 清栈缓冲，避免凭据残留 */
    memset(appid, 0, sizeof(appid));
    memset(lic, 0, sizeof(lic));
    memset(ak, 0, sizeof(ak));
    memset(sk, 0, sizeof(sk));
}

/*==============================*
 *   brtc-instance-get           *
 *   方式一: 查看实例参数         *
 *==============================*/
#if !AXK_USE_METHOD_2
/**
 * @brief 查询 BRTC 实例参数（方式一）。
 */
static void at_brtc_instance_get(char *buf, int len, int argc, char **argv)
{
    (void)buf; (void)len; (void)argc; (void)argv;

    char inst_id[128] = {0};
    char token[256] = {0};
    int ret = axk_rtc_get_instance(inst_id, sizeof(inst_id),
                                   token, sizeof(token));
    bool failed = axk_rtc_is_params_failed();

    if (ret == 0) {
        const char *state = failed ? "cached_failed" : "cached";
        printf_at("{\"role\":\"AI board\",\"msgType\":\"brtc-instance\","
                  "\"data\":{\"instance_id\":\"%s\",\"token\":\"%s\",\"state\":\"%s\"},"
                  "\"status\":\"OK\"}\r\n",
                  inst_id, token, state);
    } else {
        printf_at("{\"role\":\"AI board\",\"msgType\":\"brtc-instance\","
                  "\"data\":{\"instance_id\":\"\",\"token\":\"\",\"state\":\"none\"},"
                  "\"status\":\"OK\",\"note\":\"use brtc-instance-set to set\"}\r\n");
    }
    printf("[BAIDU-RTC-AT] instance_id=%s\r\n", inst_id);
}
#endif /* !AXK_USE_METHOD_2 */

/*==============================*
 *   ota-status                  *
 *   查询 OTA 状态和固件版本     *
 *==============================*/
/**
 * @brief 查询 OTA 状态和固件版本。
 */
static void at_ota_status(char *buf, int len, int argc, char **argv)
{
    (void)buf; (void)len; (void)argc; (void)argv;

    /* 仅真正处于升级过程时为真：版本自查阶段不算升级中 */
    bool ota_in_progress = ota_running;

    printf_at("{\"msgType\":\"ota-status\","
              "\"fw_version\":\"%s\","
              "\"hw_version\":\"%s\","
              "\"product\":\"%s\","
              "\"ota_in_progress\":%s}\r\n",
              version_info.fw_version,
              version_info.hw_version,
              axk_ota_device_info_get()->product_key,
              ota_in_progress ? "true" : "false");
}

/*==============================*
 *   串口唤醒回调                *
 *==============================*/
/**
 * @brief 语音芯片串口唤醒事件：发布唤醒事件，由 MCP 模块渲染提示。
 */
static int at_uart_wakeup_callback(char *data, int len)
{
    (void)data;
    (void)len;

    axk_event_publish(AXK_EVENT_WAKE, NULL);
    return 0;
}

/*==============================*
 *   stack-hwm：任务栈水位诊断   *
 *==============================*/
/**
 * @brief 输出各任务的栈高水位（诊断用）。
 *
 * 高水位是任务自创建以来的栈用量峰值，单位为 FreeRTOS 内部栈类型
 * （32 位平台占 4 字节，故字节数 = 高水位 × 4）。该值与任务创建时的申请量
 * 之差即剩余余量；余量偏小时应调整申请量。
 */
static void at_stack_hwm(char *buf, int len, int argc, char **argv)
{
    (void)buf; (void)len; (void)argc; (void)argv;

    UBaseType_t num = uxTaskGetNumberOfTasks();
    if (num == 0) {
        printf_at(CLI_MSG_ERROR, "no task");
        return;
    }

    TaskStatus_t *status = (TaskStatus_t *)pvPortMalloc(num * sizeof(TaskStatus_t));
    if (status == NULL) {
        printf_at(CLI_MSG_ERROR, "no mem");
        return;
    }

    num = uxTaskGetSystemState(status, num, NULL);
    for (UBaseType_t i = 0; i < num; i++) {
        printf_at("{\"role\":\"AI board\",\"msgType\":\"stack-hwm\","
                  "\"data\":{\"task\":\"%s\",\"prio\":%u,\"hwm\":%u}}\r\n",
                  status[i].pcTaskName,
                  (unsigned)status[i].uxCurrentPriority,
                  (unsigned)status[i].usStackHighWaterMark);
    }
    vPortFree(status);
}

/*==============================*
 *   webprov：网页配网入口       *
 *==============================*/
/* 配网阶段名：start 与 status 两处应答共用，避免同一状态写成两个字符串。 */
static const char *at_webprov_state_str(void)
{
    switch (axk_webprov_get_state()) {
        case AXK_WEBPROV_AP_UP:      return "ap_up";
        case AXK_WEBPROV_CONNECTING: return "connecting";
        case AXK_WEBPROV_SUCCESS:    return "ok";
        case AXK_WEBPROV_FAIL:       return "fail";
        default:                     return "idle";
    }
}

/**
 * @brief 配网启停与状态查询（控制台入口，与语音命令词走同一入口）。
 *
 * 用法：webprov start 进入配网；webprov stop 退出配网并恢复自动重连；
 * webprov status 查询当前阶段。启动失败按原因分档提示：未提供热点能力的
 * 目标会退回该芯片可用的配网方式，热点启动失败与资源不足分别提示，
 * 便于区分定位。
 */
static void at_webprov(char *buf, int len, int argc, char **argv)
{
    (void)buf; (void)len;

    if (argc != 2) {
        printf_at(CLI_MSG_ERROR, "webprov [start|stop|status]");
        return;
    }
    if (strcmp(argv[1], "start") == 0) {
        int ret = axk_prov_enter();
        if (ret == 0) {
            /* 阶段名取真实值而非固定 ap_up：启动过程中若服务任务已经收尾
             * （例如套接字开不出来），这里必须如实回答 idle——
             * 固定写 ap_up 会让调用方以为热点可用，实际连页面都没有。 */
            printf_at("{\"role\":\"AI board\",\"msgType\":\"webprov\","
                      "\"data\":{\"state\":\"%s\",\"ap\":\"%s\"},\"status\":\"OK\"}\r\n",
                      at_webprov_state_str(), axk_webprov_get_ap_ssid());
        } else if (ret == AXK_WEBPROV_ERR_UNSUPPORTED) {
            printf_at(CLI_MSG_ERROR, "webprov: unsupported on this target");
        } else if (ret == AXK_WEBPROV_ERR_SESSION_ACTIVE) {
            printf_at(CLI_MSG_ERROR, "webprov: dialogue in progress, retry after it ends");
        } else if (ret == AXK_WEBPROV_ERR_AP_START) {
            printf_at(CLI_MSG_ERROR, "webprov: softap start failed");
        } else {
            printf_at(CLI_MSG_ERROR, "webprov: out of memory");
        }
    } else if (strcmp(argv[1], "stop") == 0) {
        int ret = axk_prov_stop();
        if (ret == 0) {
            printf_at("{\"role\":\"AI board\",\"msgType\":\"webprov\","
                      "\"data\":{\"state\":\"idle\"},\"status\":\"OK\"}\r\n");
        } else {
            printf_at(CLI_MSG_ERROR, "webprov: stop timeout");
        }
    } else if (strcmp(argv[1], "status") == 0) {
        printf_at("{\"role\":\"AI board\",\"msgType\":\"webprov\","
                  "\"data\":{\"state\":\"%s\",\"ap\":\"%s\",\"target\":\"%s\","
                  "\"phase\":\"%s\",\"heap\":%u},\"status\":\"OK\"}\r\n",
                  at_webprov_state_str(), axk_webprov_get_ap_ssid(),
                  axk_webprov_get_target_ssid(), axk_webprov_get_phase(),
                  (unsigned)axk_task_get_free_heap());
    } else if (strcmp(argv[1], "last-result") == 0) {
        /* 诊断输出：打印协议栈给出的原始接入结果码（-1 表示无结果或本芯片不提供） */
        int status_code = -1;
        int reason_code = -1;
        axk_hal_wifi_conn_result_t res = AXK_HAL_WIFI_CONN_UNKNOWN;

        (void)axk_hal_wifi_get_connect_result(axk_webprov_get_target_ssid(), &res,
                                              &status_code, &reason_code);
        printf_at("{\"role\":\"AI board\",\"msgType\":\"webprov\","
                  "\"data\":{\"result\":%d,\"status\":%d,\"reason\":%d},"
                  "\"status\":\"OK\"}\r\n",
                  (int)res, status_code, reason_code);
    } else {
        printf_at(CLI_MSG_ERROR, "webprov [start|stop|status|last-result]");
    }
}

/*==============================*
 *   命令表与模块描述符          *
 *==============================*/
/* 命令表放入 SDK .static_cli_cmds section（静态注册）：
 * 动态注册槽位上限 8 条，静态注册不受限；显式注册保留（框架按指针判重，不会重复）。 */
const static struct cli_command s_at_cmds[] STATIC_CLI_CMD_ATTRIBUTE = {
    {"system-info", "show system info", at_system_info},
    {"wifi-status", "show wifi status", at_wifi_status},
    {"reboot", "reboot device", at_reboot},
    {"log-enable", "log enable <0 ro 1>", at_log_enable},
    {"play-tone", "play tone <1~29> (9~19 unavailable)", at_play_tone},
    {"stack-hwm", "show task stack high water mark", at_stack_hwm},
    {"webprov", "webprov <start|stop|status>", at_webprov},
#if !AXK_USE_METHOD_2
    {"brtc-instance-set", "set instance_id token for method 1", at_brtc_instance_set},
    {"brtc-instance-get", "show current instance_id token", at_brtc_instance_get},
#endif
    {"brtc-appid-set", "set app_id", at_brtc_appid_set},
    {"brtc-license-set", "set license_key", at_brtc_license_set},
    {"brtc-aksk-set", "set ak sk (space separated)", at_brtc_aksk_set},
    {"brtc-config-get", "query config status", at_brtc_config_get},
    {"ota-status", "Query OTA status and firmware version", at_ota_status},
    {"volume-set", "volume set <0~100>", at_volume_set},
    {"volume-check", "volume check", at_volume_check},
    {"baudrate-set", "uart baudrate", at_uart_baudrate},
    {"wake-up", "controlling AI wakeup", at_ai_wake_up},
};

/* 使用链接库时由 .a 提供工厂/MCP 模式命令；无库测试不引用。 */
#ifdef AXK_USE_PRIVATE_LIBS
extern void axk_at_register_private_cmds(void);
#endif

/**
 * @brief 模块初始化：挂载 UART 唤醒回调并注册命令表。
 */
static int at_init(void)
{
    set_preserve_quotes(1);
    const axk_hal_voice_cbs_t voice_cbs = { .on_uart_wakeup = at_uart_wakeup_callback };
    axk_hal_voice_set_cbs(&voice_cbs);
    aos_cli_register_commands(s_at_cmds,
                              sizeof(s_at_cmds) / sizeof(s_at_cmds[0]));
#ifdef AXK_USE_PRIVATE_LIBS
    axk_at_register_private_cmds();
#endif
    return 0;
}

/* AT 模块描述符 */
const axk_module_t g_axk_at_module = {
    .name = "at",
    .init = at_init,
};
