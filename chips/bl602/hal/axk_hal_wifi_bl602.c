/**
 * @file      axk_hal_wifi_bl602.c
 * @brief     BL602 WiFi HAL 实现
 * @author    Master-Yang
 * @date      2026-08-24
 * @version   1.0.0
 *
 * 实现 app/hal/api/axk_hal_wifi.h 契约：
 * - 事件回调（yloop 上下文）只做平台事件 → AXK 事件的翻译，
 *   产品编排（重连策略 / 语音播报 / 通知 RTC / OTA 触发）由 app 层负责；
 * - 连接状态权威值由 app 维护，本层 is_connected 仅供启动同步；
 * - 扫描结果缓存在本层，SCAN_DONE 事件携带数量，结果按需读取。
 */

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <FreeRTOS.h>
#include <task.h>

#include <bl_wifi.h>
#include <hal_wifi.h>
#include <wifi_mgmr_ext.h>
#include <wifi_mgmr.h>
#include <aos/yloop.h>
#include <aos/kernel.h>

#include <bl60x_fw_api.h>

#include "axk_hal_wifi.h"

/* 扫描结果缓存上限 */
#define AXK_HAL_WIFI_SCAN_MAX 32

/* 扫描进行标志：驱动漏报完成回调时按超时自行释放 */
#define AXK_WIFI_SCAN_BUSY_TIMEOUT_MS 15000

/* 断开/禁用等待迭代数（100ms × 20 = 2s）：
 * 接口可能已被 SDK 移除（如重连耗尽），等待超时后强制继续，
 * 由后续 enable 重建接口，避免长等待卡死。 */
#define AXK_HAL_WIFI_STA_WAIT_LOOPS 20

/* 已注册事件回调与参数 */
static axk_hal_wifi_evt_cb_t s_evt_cb = NULL;
static void *s_evt_arg = NULL;

/* STA 接口句柄（wifi_mgmr） */
static wifi_interface_t s_sta_if = NULL;

/* 本层链路状态（仅启动同步用） */
static bool s_link_connected = false;

/* 扫描结果缓存 */
static axk_hal_wifi_ap_t s_scan_aps[AXK_HAL_WIFI_SCAN_MAX];
static int s_scan_count = 0;
static volatile bool s_scan_busy;
static volatile uint32_t s_scan_busy_tick;

/**
 * @brief 将平台断开原因映射为芯片无关断开原因。
 */
static axk_hal_wifi_disc_reason_t map_disc_reason(int raw)
{
    switch (raw) {
    case WLAN_FW_SUCCESSFUL:
    case WLAN_FW_DISCONNECT_BY_USER_WITH_DEAUTH:
    case WLAN_FW_DISCONNECT_BY_USER_NO_DEAUTH:
    case WLAN_FW_CONNECT_ABORT_BY_USER_WITH_DEAUTH:
    case WLAN_FW_CONNECT_ABORT_BY_USER_NO_DEAUTH:
        return AXK_HAL_WIFI_DISC_USER;
    default:
        return AXK_HAL_WIFI_DISC_FAILED;
    }
}

/* wifi_mgmr 后台配置 */
static wifi_conf_t s_wifi_conf = {
    .country_code = "CN",
};

/* PMK 预计算缓冲（wifi_mgmr 内部引用） */
static char s_wifi_pmk[68];

/**
 * @brief 发布事件到注册回调。
 */
static void wifi_publish(axk_hal_wifi_evt_t evt,
                         axk_hal_wifi_disc_reason_t reason, int ap_count)
{
    axk_hal_wifi_evt_info_t info;

    if (s_evt_cb == NULL) {
        return;
    }
    info.evt = evt;
    info.reason = reason;
    info.ap_count = ap_count;
    s_evt_cb(&info, s_evt_arg);
}

/**
 * @brief 扫描结果收集回调：按 RSSI 保留最强的一组。
 *
 * 缓存满时替换最弱项，而不是丢弃后续项：BLUFI/webprov 只取前 16~24 条，
 * 若按扫描顺序截断，强信号的目标 AP 可能不在前段。
 */
static void scan_item_parse(wifi_mgmr_ap_item_t *env, uint32_t *param1,
                            wifi_mgmr_ap_item_t *item)
{
    axk_hal_wifi_ap_t *aps = (axk_hal_wifi_ap_t *)env;
    axk_hal_wifi_ap_t *dst;
    uint32_t len;

    (void)param1;
    if (item == NULL) {
        return;
    }
    if (s_scan_count < AXK_HAL_WIFI_SCAN_MAX) {
        dst = &aps[s_scan_count++];
    } else {
        int weakest = 0;
        int i;

        for (i = 1; i < AXK_HAL_WIFI_SCAN_MAX; i++) {
            if (aps[i].rssi < aps[weakest].rssi) {
                weakest = i;
            }
        }
        if (item->rssi <= aps[weakest].rssi) {
            return;
        }
        dst = &aps[weakest];
    }
    memset(dst, 0, sizeof(*dst));
    len = item->ssid_len < (uint32_t)(sizeof(dst->ssid) - 1)
              ? item->ssid_len : (uint32_t)(sizeof(dst->ssid) - 1);
    memcpy(dst->ssid, item->ssid, len);
    memcpy(dst->bssid, item->bssid, 6);
    dst->rssi = item->rssi;
    dst->channel = item->channel;
    dst->authmode = (item->auth <= 3) ? item->auth : 4; /* 4=other */
    dst->enterprise = false;   /* 本芯片的扫描项不区分企业级网络 */
}

/**
 * @brief 扫描完成回调：填充缓存、按 RSSI 降序，然后发布 SCAN_DONE。
 */
static void scan_complete(void *data, void *param)
{
    (void)data;
    (void)param;
    s_scan_count = 0;
    wifi_mgmr_scan_ap_all((wifi_mgmr_ap_item_t *)s_scan_aps, NULL,
                          scan_item_parse);
    /* 调用方按前 N 条展示/上报：把最强的排到最前，避免目标 AP 被截掉 */
    for (int i = 1; i < s_scan_count; i++) {
        axk_hal_wifi_ap_t key = s_scan_aps[i];
        int j = i - 1;

        while (j >= 0 && s_scan_aps[j].rssi < key.rssi) {
            s_scan_aps[j + 1] = s_scan_aps[j];
            j--;
        }
        s_scan_aps[j + 1] = key;
    }
    /* 缓存就绪后再清忙标志：调用方看到“空闲”时结果已经可读 */
    s_scan_busy = false;
    wifi_publish(AXK_HAL_WIFI_EVT_SCAN_DONE, -1, s_scan_count);
}

/**
 * @brief yloop WiFi 事件回调：翻译为 AXK 事件。
 */
static void wifi_event_cb(input_event_t *event, void *private_data)
{
    (void)private_data;
    switch (event->code) {
    case CODE_WIFI_ON_INIT_DONE:
        wifi_mgmr_start_background(&s_wifi_conf);
        break;
    case CODE_WIFI_ON_MGMR_DONE:
        /* 内部就绪，无对外事件 */
        break;
    case CODE_WIFI_ON_SCAN_DONE:
        /* 扫描完成由 wifi_mgmr_scan 回调统一处理 */
        break;
    case CODE_WIFI_ON_CONNECTING:
        wifi_publish(AXK_HAL_WIFI_EVT_CONNECTING, -1, -1);
        break;
    case CODE_WIFI_CMD_RECONNECT:
        break;
    case CODE_WIFI_ON_CONNECTED:
        /* 清除 dhcp_started 残留，防止配网后 DHCP 死锁 */
        {
            extern int wifi_netif_dhcp_stop(struct netif *netif);
            wifi_netif_dhcp_stop(&wifiMgmr.wlan_sta.netif);
        }
        s_link_connected = true;
        wifi_publish(AXK_HAL_WIFI_EVT_CONNECTED, -1, -1);
        break;
    case CODE_WIFI_ON_DISCONNECT:
        s_link_connected = false;
        wifi_publish(AXK_HAL_WIFI_EVT_DISCONNECTED,
                     map_disc_reason((int)event->value), -1);
        break;
    case CODE_WIFI_ON_GOT_IP:
        wifi_publish(AXK_HAL_WIFI_EVT_GOT_IP, -1, -1);
        break;
    default:
        break;
    }
}

/**
 * @brief 断开 STA 并释放接口（内部）：等待状态回 IDLE 后 disable，
 *        超时强制继续（接口可能已被 SDK 移除），句柄必须清空。
 */
static void sta_disconnect_internal(void)
{
    int i;
    int state;

    if (s_sta_if == NULL) {
        return;
    }
    wifi_mgmr_sta_autoconnect_disable();
    /* 确保 STA 已断开后再 disable（wifi_mgmr 约束） */
    vTaskDelay(1000);

    wifi_mgmr_sta_disconnect();
    for (i = 0; i < AXK_HAL_WIFI_STA_WAIT_LOOPS; i++) {
        wifi_mgmr_state_get(&state);
        if (state == WIFI_STATE_IDLE || state == WIFI_STATE_WITH_AP_IDLE ||
            state == WIFI_STATE_DISCONNECT ||
            state == WIFI_STATE_WITH_AP_DISCONNECT) {
            break;
        }
        vTaskDelay(100);
    }

    wifi_mgmr_sta_disable(NULL);
    for (i = 0; i < AXK_HAL_WIFI_STA_WAIT_LOOPS; i++) {
        wifi_mgmr_state_get(&state);
        if (state == WIFI_STATE_IDLE || state == WIFI_STATE_WITH_AP_IDLE) {
            break;
        }
        vTaskDelay(100);
    }

    /* 残留句柄会导致后续 enable+connect 被跳过，必须清空 */
    s_sta_if = NULL;
}

/**
 * @brief 初始化 WiFi 子系统并注册事件回调（HAL 契约）。
 */
int axk_hal_wifi_init(axk_hal_wifi_evt_cb_t cb, void *arg)
{
    if (cb == NULL) {
        return -1;
    }
    s_evt_cb = cb;
    s_evt_arg = arg;

    aos_register_event_filter(EV_WIFI, wifi_event_cb, NULL);
    hal_wifi_start_firmware_task();
    aos_post_event(EV_WIFI, CODE_WIFI_ON_INIT_DONE, 0);
    return 0;
}

/**
 * @brief 反初始化 WiFi 子系统（HAL 契约）。
 */
int axk_hal_wifi_deinit(void)
{
    s_evt_cb = NULL;
    aos_unregister_event_filter(EV_WIFI, wifi_event_cb, NULL);
    return 0;
}

/**
 * @brief 以 STA 模式连接 AP（HAL 契约）。
 */
int axk_hal_wifi_sta_connect(const char *ssid, const char *pwd)
{
    if (ssid == NULL || ssid[0] == '\0') {
        return -1;
    }
    if (pwd != NULL && pwd[0] != '\0') {
        wifi_mgmr_psk_cal((char *)pwd, (char *)ssid, strlen(ssid),
                          s_wifi_pmk);
    }

    sta_disconnect_internal();
    s_sta_if = wifi_mgmr_sta_enable();
    if (s_sta_if == NULL) {
        return -1;
    }
    wifi_mgmr_sta_connect(s_sta_if, (char *)ssid, (char *)pwd,
                          NULL, NULL, 0, 0);
    return 0;
}

/**
 * @brief 断开当前 STA 连接（HAL 契约）。
 */
int axk_hal_wifi_sta_disconnect(void)
{
    sta_disconnect_internal();
    return 0;
}

/**
 * @brief 启用/禁用自动重连（HAL 契约）。
 */
int axk_hal_wifi_sta_autoconnect(bool enable)
{
    if (enable) {
        wifi_mgmr_sta_autoconnect_enable();
    } else {
        wifi_mgmr_sta_autoconnect_disable();
    }
    return 0;
}

/**
 * @brief 查询链路是否已连接（HAL 契约，供启动同步）。
 */
bool axk_hal_wifi_sta_is_connected(void)
{
    return s_link_connected;
}

/**
 * @brief 获取 STA MAC 地址（HAL 契约）。
 */
int axk_hal_wifi_get_mac(uint8_t mac[6])
{
    if (mac == NULL) {
        return -1;
    }
    wifi_mgmr_sta_mac_get(mac);
    return 0;
}

/**
 * @brief 获取当前 STA 信号强度（HAL 契约）。
 */
int axk_hal_wifi_get_rssi(int *rssi)
{
    if (rssi == NULL) {
        return -1;
    }
    return wifi_mgmr_rssi_get(rssi);
}

/**
 * @brief 获取 STA 当前 IPv4 地址（HAL 契约，点分十进制）。
 */
int axk_hal_wifi_get_ip(char *ip_str, size_t len)
{
    uint32_t ip = 0, gw = 0, mask = 0;

    if (ip_str == NULL || len == 0) {
        return -1;
    }
    wifi_mgmr_sta_ip_get(&ip, &gw, &mask);
    snprintf(ip_str, len, "%lu.%lu.%lu.%lu",
             (unsigned long)(ip & 0xFF),
             (unsigned long)((ip >> 8) & 0xFF),
             (unsigned long)((ip >> 16) & 0xFF),
             (unsigned long)((ip >> 24) & 0xFF));
    return 0;
}

/**
 * @brief 启动异步扫描（HAL 契约）。
 */
int axk_hal_wifi_scan_start(void)
{
    int ret;

    /* 先置忙再下发：完成回调可能在调用返回前触发，后置位会把完成事件
     * 误判成“扫描仍在进行”。下发失败时立即清掉。 */
    s_scan_busy_tick = xTaskGetTickCount();
    s_scan_busy = true;
    ret = wifi_mgmr_scan(NULL, scan_complete);
    if (ret != 0) {
        s_scan_busy = false;
    }
    return ret;
}

/**
 * @brief 查询扫描是否仍在进行（HAL 契约）。
 */
bool axk_hal_wifi_scan_is_busy(void)
{
    if (!s_scan_busy) {
        return false;
    }
    if ((xTaskGetTickCount() - s_scan_busy_tick) * portTICK_PERIOD_MS >=
        AXK_WIFI_SCAN_BUSY_TIMEOUT_MS) {
        s_scan_busy = false;   /* 驱动漏报完成回调：超时后按空闲处理 */
        return false;
    }
    return true;
}

/**
 * @brief 获取扫描结果（HAL 契约，SCAN_DONE 后调用）。
 */
int axk_hal_wifi_scan_get_results(axk_hal_wifi_ap_t *aps, int max_count)
{
    int n;

    if (aps == NULL || max_count <= 0) {
        return -1;
    }
    n = (s_scan_count < max_count) ? s_scan_count : max_count;
    memcpy(aps, s_scan_aps, sizeof(axk_hal_wifi_ap_t) * (size_t)n);
    return n;
}

/* ======================== 实时网络名查询（供配网校验接入目标） ======================== */

/*
 * 本芯片暂未实现：调用方是网页配网状态机，而网页配网的实现范围不含本芯片（见上）。
 * 按契约返回"不支持"，调用方据此不做接入目标校验——但网页配网在本芯片本就不启动，
 * 故不产生行为差异。本芯片 SDK 的 `wifi_mgmr_sta_connect_ind_stat_get()` 可取到
 * 含 ssid 的结构体，将来启用配网时按其语义实现，不在此处复刻未经验证的取值。
 */
int axk_hal_wifi_get_ssid(char *ssid, size_t len)
{
    if (ssid != NULL && len > 0) {
        ssid[0] = '\0';
    }
    return -1;   /* 当前不支持 */
}

/* ======================== 接入结果查询（供配网判定失败原因） ======================== */

/*
 * 本芯片暂未实现：该查询的调用方是网页配网状态机，而网页配网的实现范围不含本芯片
 * （见上）。按契约返回"不支持"，调用方据此退回超时判定，行为不会退化。
 * 本芯片协议栈同样提供取结果的接口（`wifi_mgmr_sta_connect_ind_stat_get`，
 * 见 chips/bl602/sdk/components/network/wifi_manager），若将来启用配网再按其
 * 结构体字段实现映射，不在此处复刻未经验证的映射。
 */
int axk_hal_wifi_get_connect_result(const char *ssid,
                                    axk_hal_wifi_conn_result_t *result,
                                    int *status_code, int *reason_code)
{
    (void)ssid;
    (void)status_code;
    (void)reason_code;
    if (result != NULL) {
        *result = AXK_HAL_WIFI_CONN_UNKNOWN;
    }
    return -1;   /* 当前不支持 */
}

/* ======================== 临时热点（配网用） ======================== */

/*
 * 本芯片不提供网页配网，按契约以"不支持"应答。
 * 一次配网会话需约 12.6 KB 运行期内存（任务栈 8 KB + 收发缓冲 4.4 KB），
 * 需在可用堆与 BLE 配网之间取舍。协议栈提供 AP 启动接口
 * （wifi_mgmr_ap_start / _adv），本文件不实现该能力。
 */

bool axk_hal_wifi_ap_supported(void)
{
    return false;
}

int axk_hal_wifi_ap_start(const axk_hal_wifi_ap_cfg_t *cfg)
{
    (void)cfg;
    return -1;   /* 当前不支持 */
}

int axk_hal_wifi_ap_stop(void)
{
    return 0;    /* 未启动过，幂等返回 */
}

int axk_hal_wifi_ap_get_ip(char *ip_str, size_t len)
{
    (void)ip_str;
    (void)len;
    return -1;   /* 当前不支持 */
}

bool axk_hal_wifi_ap_has_sta(void)
{
    return false;   /* 本芯片未提供热点能力 */
}
