/**
 * @file      blufi_main.h
 * @brief     BLUFI 配网状态机接口
 * @author    Master-Yang
 * @date      2026-08-28
 * @version   1.0.0
 *
 * BLUFI 配网：BLE 配网服务 + WiFi 连接编排。
 * 平台访问经 axk_hal_ble / axk_hal_wifi / axk_hal_random。
 */

#ifndef AXK_BLUFI_MAIN_H
#define AXK_BLUFI_MAIN_H

#include <stdbool.h>
#include <stdint.h>

/* 配网配置（WiFi 参数 + 广播名） */
typedef struct {
    char ssid[33];
    char pwd[64];
    uint8_t bssid[6];
} cwjap_param_t;

typedef struct {
    uint8_t cwmode;   /* wifi_mode_t: 0 none 1 sta 2 softap 3 sta_ap */
    struct {
        cwjap_param_t cwjap_param;
        uint8_t state;
    } sta;
    struct {
        char blufiname[31];
    } ble;
} blufi_config_t;

/* WiFi 连接状态（配网上报用） */
typedef enum {
    BLUFI_STATION_DISCONNECTED = -1,
    BLUFI_STATION_CONNECTED = 1,
    BLUFI_STATION_GOT_IP = 0,
} blufi_jap_state_t;

/* 配网上报的额外信息 */
typedef struct {
    uint8_t sta_bssid[6];
    bool sta_bssid_set;
    uint8_t *sta_ssid;
    int sta_ssid_len;
    uint8_t *sta_passwd;
    int sta_passwd_len;
    uint8_t *softap_ssid;
    int softap_ssid_len;
    uint8_t *softap_passwd;
    int softap_passwd_len;
    bool softap_authmode_set;
    uint8_t softap_authmode;
    bool softap_max_conn_num_set;
    uint8_t softap_max_conn_num;
    bool softap_channel_set;
    uint8_t softap_channel;
} axk_blufi_extra_info_t;

/* 扫描到的 AP 记录（配网上报用） */
typedef struct {
    char ssid[33];
    int8_t rssi;
} _blufi_ap_record_t;

/* STA 连接状态（配网上报用） */
typedef enum {
    _BLUFI_STA_CONN_SUCCESS = 0,
    _BLUFI_STA_CONN_FAIL = 1,
} axk_blufi_sta_conn_state_t;

/**
 * @brief  启动 BLUFI 配网。
 * @return  0 成功；负值错误码
 */
int axk_blufi_start(void);

/**
 * @brief  停止 BLUFI 配网并恢复 WiFi 自动连接。
 */
void axk_blufi_stop(void);

/**
 * @brief  查询 BLUFI 配网是否已在进行。
 */
bool axk_blufi_is_active(void);

#endif /* AXK_BLUFI_MAIN_H */
