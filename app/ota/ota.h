/**
 * @file      ota.h
 * @brief     OTA 编排接口
 * @author    Master-Yang
 * @date      2026-08-28
 * @version   1.0.0
 *
 * OTA 任务创建、状态上报与 LED 指示。任务函数由预编译 OTA 库提供。
 */

#ifndef AXK_OTA_APP_H
#define AXK_OTA_APP_H

#include <stdbool.h>

#include "axk_rtc_cfg.h"

/**
 * @brief  按需创建 WiFi 固件 OTA 任务（幂等，受冷却窗口约束）。
 */
void axk_start_wifi_ota_task_if_needed(void);

/**
 * @brief  立即创建 WiFi 固件 OTA 任务，绕过冷却窗口。
 *
 * 供产测命令使用；已有任务在跑时不重复创建。
 */
void axk_ota_check_now(void);

/**
 * @brief  按需创建语音模组 OTA 任务（幂等）。
 */
void axk_start_vb6824_ota_task_if_needed(void);

/**
 * @brief  检查并上报上次 OTA 状态。
 */
void axk_check_and_report_ota_status(void);

/**
 * @brief  注册语音模块固件升级检测回调。
 */
void axk_ota_register_voice_cb(void);

/**
 * @brief  语音模组 OTA 检测回调（置 ota_running 并上报）。
 */
int axk_ota_voice_check_cb(const char *flash_version,
                            const char *vb6824_version);

/**
 * @brief  创建 OTA LED 指示任务。
 */
void axk_ota_led_task_create(void);

/**
 * @brief  更新 version_info 的产品名（开机横幅构建后调用）。
 */
void axk_ota_set_product_name(const char *name);

/**
 * @brief  查询 OTA 任务是否在进行（任一 OTA 任务句柄非空）。
 *
 * OTA 独占期间，唤醒词、语音命令、配网入口与串口控制台命令都应据此让路。
 * @return true 表示 OTA 任务存在；false 表示无 OTA。
 */
bool axk_ota_is_busy(void);

/**
 * @brief  获取 OTA 平台参数（由链接库提供；未链接库时为空）。
 */
const ota_device_info_t *axk_ota_device_info_get(void);

/**
 * @brief  OTA 独占状态。
 *
 * OTA 是上电后优先级最高的软件业务；PENDING/ACTIVE/FAIL 期间除 OTA 白名单
 * （传输、进度、22/23/24 提示、OTA 灯、复位）外，其余业务全部让位。
 */
typedef enum {
    AXK_OTA_STATE_IDLE = 0,     /**< 无 OTA，正常业务 */
    AXK_OTA_STATE_PENDING,      /**< 已判定 OTA，等待传输 */
    AXK_OTA_STATE_ACTIVE,       /**< 正在传输/写入 */
    AXK_OTA_STATE_DONE,         /**< 成功，等待复位 */
    AXK_OTA_STATE_FAIL,         /**< 失败，等待恢复 */
} axk_ota_state_t;

/**
 * @brief  查询当前 OTA 状态。
 */
axk_ota_state_t axk_ota_get_state(void);

/**
 * @brief  OTA 是否处于独占态（PENDING/ACTIVE/FAIL）。
 */
bool axk_ota_is_exclusive(void);

/**
 * @brief  OTA 是否处于待执行/执行中（PENDING/ACTIVE）。
 *
 * 用于上电时决定是否启动 Wi-Fi：7014 本地 OTA 不需要 Wi-Fi，FAIL 状态
 * 允许 616CL 联网 OTA，因此两个判断分开。
 */
bool axk_ota_is_pending_or_active(void);

/**
 * @brief  进入 OTA 独占态：停 RTC/云端、音频、配网，置提示音门控。
 * @param  state  PENDING 或 ACTIVE
 */
void axk_ota_enter_exclusive(axk_ota_state_t state);

/**
 * @brief  退出 OTA 独占态（成功/失败/放弃），恢复普通提示音门控。
 * @param  state  IDLE/DONE/FAIL
 */
void axk_ota_exit_exclusive(axk_ota_state_t state);

/**
 * @brief  上电尽早判定 7014 本地 OTA 包；有效时进入 PENDING，压制上电提示。
 */
void axk_ota_boot_check(void);

#endif /* AXK_OTA_APP_H */
