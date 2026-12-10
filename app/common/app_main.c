/**
 * @file      app_main.c
 * @brief     应用启动序列与开机横幅
 * @author    Master-Yang
 * @date      2026-08-28
 * @version   1.0.0
 *
 * 启动顺序：系统/网络就绪 → KV → 共享环形缓冲 → 语音模块通信链路 →
 * 板初始化 → RTC 硬件 → OTA 判定与上电提示 → 可插拔模块 → OTA 状态与
 * LED → WiFi 任务。
 * 平台访问经 HAL / components。
 */

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <FreeRTOS.h>
#include <task.h>

#include <easyflash.h>

#include "app_main.h"
#include "axk_pal/axk_pal_storage.h"
#include "axk_hal_boot.h"
#include "axk_hal_ble.h"
#include "axk_hal_wifi.h"
#include "axk_config.h"
#include "axk_chip.h"
#include "axk_hal_voice.h"
#include "axk_ringbuff.h"
#include "axk_event.h"
#include "axk_module.h"
#include "kv.h"
#include "axk_rtc_hw.h"
#include "axk_rtc_main.h"
#include "axk_rtc_volume.h"
#include "axk_voice_pipeline.h"
#include "axk_rtc_cfg.h"
#include "axk_hw_cfg.h"
#include "ota.h"
#include "factory_reset.h"
#include "axk_wifi_link.h"
#include "mcp.h"
#include "at.h"
#include "axk_voice_cmd.h"

/* ABI：SDK debug.c 引用的输出开关 */
/* 默认关闭 SDK 日志输出（MCP 模式），可通过 log-enable 1 打开 */
uint8_t printf_enble = 0;

/* 产品配置全局 */
uint8_t g_axk_config_led = false;
uint32_t g_axk_uart_baudrate = 115200;

/* ABI：SDK console 输出（协议通道，不受 printf_enble 门控） */
extern int printf_at(const char *fmt, ...);

/**
 * @brief 开机横幅（Auth/Open 动态 + 板标识 + 双 MAC + 版本）。
 * @note  直接经 printf_at 输出（不走事件总线），并在音频任务启动前调用，
 *        避免横幅与 [AUDIO] 等并发输出在串口上交错。
 */
static void print_boot_info(void)
{
    char auth[8] = "Open";
    uint8_t wifi_mac[6] = {0};
    uint8_t ble_mac[6] = {0};
    const char *sdk_ver = "unknown";
    char sdk_ver_disp[64] = {0};
    char product[32];
    char voice_ver[24] = "unknown";
    uint8_t saved_printf = printf_enble;
    int i;

    /* 横幅期间关闭 SDK printf，避免 WiFi/语音日志插进横幅或截断行长；
     * printf_at 走协议通道，不受 printf_enble 影响。 */
    printf_enble = 0;
    vTaskDelay(pdMS_TO_TICKS(10));

    axk_hal_wifi_get_mac(wifi_mac);
#if AXK_PROV_BLE_FALLBACK
    /* BLE MAC：未初始化时由 HAL 直读芯片基址推导 */
    axk_hal_ble_get_mac(ble_mac);
#else
    /* 616CL 不启用蓝牙栈：公共地址按模组约定由 WiFi 基地址 +1 推导 */
    memcpy(ble_mac, wifi_mac, sizeof(ble_mac));
    for (i = 5; i >= 0; i--) {
        if (++ble_mac[i] != 0) {
            break;
        }
    }
#endif
    axk_hal_boot_get_sdk_version(&sdk_ver);

    /* 产品名：PRODUCT_NAME_MAC */
    snprintf(product, sizeof(product), "%s_%02X%02X%02X%02X%02X%02X",
             PRODUCT_NAME, wifi_mac[0], wifi_mac[1], wifi_mac[2],
             wifi_mac[3], wifi_mac[4], wifi_mac[5]);
    axk_ota_set_product_name(product);

    if (axk_rtc_is_auth_configured()) {
        strcpy(auth, "Auth");
    }

    /* 语音模组包版本：在横幅前读取，SDK 日志已在上方整体关闭，
     * 只读包版本，不查询 7014 运行标识，也不影响 OTA 判定。 */
    if (axk_hal_voice_get_package_version(voice_ver, sizeof(voice_ver)) != 0) {
        strcpy(voice_ver, "unknown");
    }

    printf_at("################################################\r\n");
    printf_at("arch:%s\r\n", AXK_RTC_DEVICE_MODEL);
    printf_at("protocol:UART-MCP\r\n");
    {
        char line[64];
        snprintf(line, sizeof(line), "board:%s,%s", AXK_BOARD_NAME, auth);
        printf_at("%s\r\n", line);
    }
    printf_at("company:Ai-Thinker|B&T\r\n");
    {
        char line[64];
        snprintf(line, sizeof(line),
                 "ble_mac:%02X%02X%02X%02X%02X%02X",
                 ble_mac[0], ble_mac[1], ble_mac[2],
                 ble_mac[3], ble_mac[4], ble_mac[5]);
        printf_at("%s\r\n", line);
    }
    {
        char line[64];
        snprintf(line, sizeof(line),
                 "wifi_mac:%02X%02X%02X%02X%02X%02X",
                 wifi_mac[0], wifi_mac[1], wifi_mac[2],
                 wifi_mac[3], wifi_mac[4], wifi_mac[5]);
        printf_at("%s\r\n", line);
    }
    {
        char line[64];
        /* 显示裁剪：去掉 git describe 后缀（如 -11-gf4c8dac01），
         * 只保留发布版本号，与对外固件版本口径一致 */
        strncpy(sdk_ver_disp, sdk_ver, sizeof(sdk_ver_disp) - 1);
        char *dash = strchr(sdk_ver_disp, '-');
        if (dash != NULL) {
            *dash = '\0';
        }
        snprintf(line, sizeof(line), "sdk_version:%s", sdk_ver_disp);
        printf_at("%s\r\n", line);
    }
    {
        char line[64];
        snprintf(line, sizeof(line), "firmware_version:%s", FW_VERSION);
        printf_at("%s\r\n", line);
    }
    {
        char line[64];
        snprintf(line, sizeof(line), "voice_version:%s", voice_ver);
        printf_at("%s\r\n", line);
        /* 等 UART 把本行送完，避免下一行 snprintf 复用栈缓冲时丢掉尾部字符 */
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    {
        char line[64];
        snprintf(line, sizeof(line), "compile_time:%s %s",
                 __DATE__, __TIME__);
        printf_at("%s\r\n", line);
    }
    printf_at("ready\r\n");
    printf_at("################################################\r\n");

    /* 横幅结束，恢复 SDK 日志开关。 */
    printf_enble = saved_printf;

    /* 开机完成状态提示（与平台约定一致） */
    vTaskDelay(pdMS_TO_TICKS(50));
    printf_at("{\"role\":\"AI board\",\"msgType\":\"status\","
              "\"data\":\"AI Start\"}\r\n");
}

/**
 * @brief WiFi 入口任务：初始化 WiFi 后自删。
 */
static void wifi_entry_task(void *param)
{
    (void)param;
    axk_wifi_provision_entry();
    vTaskDelete(NULL);
}

/**
 * @brief 启动 WiFi 相关任务。
 */
void axk_app_start_wifi_tasks(void)
{
    static bool started = false;

    if (started) {
        return;
    }
    started = true;
    xTaskCreate(wifi_entry_task, (char *)"main_entry",
                AXK_TASK_MAIN_ENTRY_STACK, NULL, AXK_TASK_MAIN_ENTRY_PRIO, NULL);
    axk_ota_led_task_create();
}

/**
 * @brief 应用入口。
 *
 * 由芯片参考配置提供的固件入口调用，且必须运行在任务上下文中：平台初始化
 * 由入口在进入本函数前完成，本函数内使用的任务、队列与延时接口均要求调度器
 * 已就绪。
 * @return  0 成功；负值错误码
 */
int axk_app_main(void)
{
    easyflash_init();

    /* 一次性清理历史固件遗留的无用 KV 键（仅 BL616CL 有实际动作）。 */
    (void)axk_pal_kv_cleanup_legacy();

    /* 从 KV 加载运行配置 */
    ef_get_u8(_printf_key, &printf_enble);
    ef_get_u8(config_led_key, &g_axk_config_led);
    axk_ef_get_u32(uart_baudrate_key, &g_axk_uart_baudrate);

    /* 环形缓冲必须先于语音模块 UART 初始化：语音模块可能在开机时
     * 仍持续上报音频流（不随主控复位），UART RX 回调会立即写入
     * 环形缓冲，未初始化会导致开机卡死。 */
    axk_ringbuff_init();
    /* 语音模块通信链路初始化：默认不使能 RX，避免外设持续上报时
     * 接收处理落在消费端（读取任务）就绪之前。 */
    axk_hal_voice_init();
    axk_chip_init();
    axk_rtc_crypto_key_init();

    /* 开机横幅：在音频任务启动前输出，避免串口交错 */
    print_boot_info();

    /* RTC 硬件初始化：创建读取任务、等待语音模块就绪并停麦。
     * 上电提示音不在这里播，先由 OTA 判定决定是否让位。 */
    axk_rtc_hw_init();

    /* 消费端就绪后再使能语音模块通道 RX：OTA 判定要查询 7014 运行标识 */
    axk_hal_voice_rx_enable();

    /* OTA 优先：完整判定本地 7014 包（含运行标识），命中时进入 PENDING，
     * 后续 8 号上电提示与 Wi-Fi/激活提示全部让位，只播 22。 */
    axk_ota_boot_check();

    /* 判定查询运行标识前会等 7014 就绪，切换任务会重置 7014 音量；
     * 走正常启动时补发一次，保证上电提示音使用用户音量。 */
    if (!axk_ota_is_pending_or_active()) {
        axk_volume_apply();
        axk_rtc_boot_prompt();
    }

    /* 可插拔模块挂载（MCP / AT） */
    {
        static const axk_module_t *const s_modules[] = {
            &g_axk_mcp_module,
            &g_axk_at_module,
        };
        axk_module_init_all(s_modules, 2);
    }

    /* 离线命令 MCP 应答闭环：创建 5 秒超时定时器并订阅 mcp-responsive */
    axk_voice_cmd_init();

#if AXK_UNIFIED_CMD_ENABLE
    /* 离线/在线统一命令：状态表、去重表、队列与 [F]: 回调 */
    axk_voice_pipeline_init();
#endif

    /* OTA 配置与状态：平台参数由链接库提供 */
    g_axk_ota_device_info = *axk_ota_device_info_get();
    axk_check_and_report_ota_status();
    axk_ota_register_voice_cb();

    /* LED 指示任务必须先于语音模块串口升级创建，升级全程才能闪烁。 */
    axk_ota_led_task_create();

    /* BOOT 长按检测：长按 10 秒触发恢复出厂；OTA/产测中由流程入口忽略。 */
    axk_factory_reset_init();

    /* 语音模块升级：升级包在本地 media 分区，上电即核对版本并升级，
     * 不依赖网络。 */
    axk_start_vb6824_ota_task_if_needed();

    /* 7014 本地 OTA 不需要 Wi-Fi：OTA 完成并重启后再联网走 616CL 网络 OTA。
     * FAIL 状态仍允许联网，便于 616CL 网络 OTA 恢复。 */
    if (axk_ota_is_pending_or_active()) {
        printf("[OTA] 7014 OTA active, Wi-Fi deferred until reboot\r\n");
    } else {
        axk_app_start_wifi_tasks();
    }
    vTaskDelete(NULL);
    return 0;
}
