/**
 * @file      blufi_protocol.h
 * @brief     BLUFI 配网协议：类型、事件与解析接口
 * @author    Master-Yang
 * @date      2026-08-28
 * @version   1.0.0
 *
 * BLUFI 协议帧解析与事件投递。事件经注册回调直调状态机
 * （替代原平台事件队列）；下行封装经发送回调走 BLE 通知。
 */

#ifndef AXK_BLUFI_PROTOCOL_H
#define AXK_BLUFI_PROTOCOL_H

#include <stdbool.h>
#include <stdint.h>

/* 协议常量（BLUFI 规范：subtype 位于 bit2-7，type 位于 bit0-1） */
#define BLUFI_TYPE_MASK      0x03
#define BLUFI_SUBTYPE_MASK   0xFC
#define BLUFI_SUBTYPE_SHIFT  2
#define BLUFI_GET_TYPE(x)            ((x) & BLUFI_TYPE_MASK)
#define BLUFI_GET_SUBTYPE(x)         (((x) & BLUFI_SUBTYPE_MASK) >> BLUFI_SUBTYPE_SHIFT)
#define BLUFI_BUILD_TYPE(t, s)       ((uint8_t)(((t) & BLUFI_TYPE_MASK) | ((s) << BLUFI_SUBTYPE_SHIFT)))

#define BLUFI_TYPE_CTRL               0
#define BLUFI_TYPE_DATA               1

#define BLUFI_TYPE_CTRL_SUBTYPE_ACK                   0x00
#define BLUFI_TYPE_CTRL_SUBTYPE_SET_SEC_MODE          0x01
#define BLUFI_TYPE_CTRL_SUBTYPE_SET_WIFI_OPMODE       0x02
#define BLUFI_TYPE_CTRL_SUBTYPE_CONN_TO_AP            0x03
#define BLUFI_TYPE_CTRL_SUBTYPE_DISCONN_FROM_AP       0x04
#define BLUFI_TYPE_CTRL_SUBTYPE_GET_WIFI_STATUS       0x05
#define BLUFI_TYPE_CTRL_SUBTYPE_DEAUTHENTICATE_STA    0x06
#define BLUFI_TYPE_CTRL_SUBTYPE_GET_VERSION           0x07
#define BLUFI_TYPE_CTRL_SUBTYPE_DISCONNECT_BLE        0x08
#define BLUFI_TYPE_CTRL_SUBTYPE_GET_WIFI_LIST         0x09

#define BLUFI_TYPE_DATA_SUBTYPE_NEG                   0x00
#define BLUFI_TYPE_DATA_SUBTYPE_STA_BSSID             0x01
#define BLUFI_TYPE_DATA_SUBTYPE_STA_SSID              0x02
#define BLUFI_TYPE_DATA_SUBTYPE_STA_PASSWD            0x03
#define BLUFI_TYPE_DATA_SUBTYPE_SOFTAP_SSID           0x04
#define BLUFI_TYPE_DATA_SUBTYPE_SOFTAP_PASSWD         0x05
#define BLUFI_TYPE_DATA_SUBTYPE_SOFTAP_MAX_CONN_NUM   0x06
#define BLUFI_TYPE_DATA_SUBTYPE_SOFTAP_AUTH_MODE      0x07
#define BLUFI_TYPE_DATA_SUBTYPE_SOFTAP_CHANNEL        0x08
#define BLUFI_TYPE_DATA_SUBTYPE_USERNAME              0x09
#define BLUFI_TYPE_DATA_SUBTYPE_CA                    0x0a
#define BLUFI_TYPE_DATA_SUBTYPE_CLIENT_CERT           0x0b
#define BLUFI_TYPE_DATA_SUBTYPE_SERVER_CERT           0x0c
#define BLUFI_TYPE_DATA_SUBTYPE_CLIENT_PRIV_KEY       0x0d
#define BLUFI_TYPE_DATA_SUBTYPE_SERVER_PRIV_KEY       0x0e
#define BLUFI_TYPE_DATA_SUBTYPE_WIFI_REP              0x0f
#define BLUFI_TYPE_DATA_SUBTYPE_REPLY_VERSION         0x10
#define BLUFI_TYPE_DATA_SUBTYPE_WIFI_LIST             0x11
#define BLUFI_TYPE_DATA_SUBTYPE_ERROR_INFO            0x12
#define BLUFI_TYPE_DATA_SUBTYPE_CUSTOM_DATA           0x13

#define BTC_BLUFI_GREAT_VER 0x01
#define BTC_BLUFI_SUB_VER   0x02

/* BLUFI 协议事件 */
typedef enum {
    AXK_BLUFI_EVENT_SET_WIFI_OPMODE,
    AXK_BLUFI_EVENT_REQ_CONNECT_TO_AP,
    AXK_BLUFI_EVENT_REQ_DISCONNECT_FROM_AP,
    AXK_BLUFI_EVENT_GET_WIFI_STATUS,
    AXK_BLUFI_EVENT_DEAUTHENTICATE_STA,
    AXK_BLUFI_EVENT_RECV_SLAVE_DISCONNECT_BLE,
    AXK_BLUFI_EVENT_GET_WIFI_LIST,
    AXK_BLUFI_EVENT_RECV_STA_BSSID,
    AXK_BLUFI_EVENT_RECV_STA_SSID,
    AXK_BLUFI_EVENT_RECV_STA_PASSWD,
    AXK_BLUFI_EVENT_RECV_SOFTAP_SSID,
    AXK_BLUFI_EVENT_RECV_SOFTAP_PASSWD,
    AXK_BLUFI_EVENT_RECV_SOFTAP_MAX_CONN_NUM,
    AXK_BLUFI_EVENT_RECV_SOFTAP_AUTH_MODE,
    AXK_BLUFI_EVENT_RECV_SOFTAP_CHANNEL,
    AXK_BLUFI_EVENT_RECV_USERNAME,
    AXK_BLUFI_EVENT_RECV_CA_CERT,
    AXK_BLUFI_EVENT_RECV_CLIENT_CERT,
    AXK_BLUFI_EVENT_RECV_SERVER_CERT,
    AXK_BLUFI_EVENT_RECV_CLIENT_PRIV_KEY,
    AXK_BLUFI_EVENT_RECV_SERVER_PRIV_KEY,
    AXK_BLUFI_EVENT_RECV_CUSTOM_DATA,
} axk_blufi_evt_t;

/* 事件载荷（指针指向协议缓冲，状态机须立即消费或拷贝） */
typedef struct {
    axk_blufi_evt_t evt;
    union {
        struct { uint8_t op_mode; } wifi_mode;
        struct { uint8_t bssid[6]; } sta_bssid;
        struct { const uint8_t *data; int len; } str;
        struct { const uint8_t *data; int len; } custom;
        struct { uint8_t value; } u8;
    } param;
} axk_blufi_evt_param_t;

/* 事件回调：协议解析结果同步投递（禁阻塞） */
typedef int (*axk_blufi_event_cb_t)(const axk_blufi_evt_param_t *param);

/* 下行发送回调：状态机实现（封装 + 加密 + BLE 通知） */
typedef int (*axk_blufi_send_cb_t)(uint8_t type, const uint8_t *data, int len);

/**
 * @brief  注册协议事件与发送回调。
 */
void blufi_protocol_set_callbacks(axk_blufi_event_cb_t evt_cb,
                                  axk_blufi_send_cb_t send_cb);

/**
 * @brief  BLUFI 协议帧解析入口（收到完整帧时调用）。
 * @param[in]  type 帧类型字节（含 subtype）
 * @param[in]  data 载荷
 * @param[in]  len  载荷长度
 */
void blufi_protocol_handler(uint8_t type, uint8_t *data, int len);

/**
 * @brief  发送封装帧（版本应答等协议内建响应）。
 */
int blufi_protocol_send(uint8_t type, const uint8_t *data, int len);

#endif /* AXK_BLUFI_PROTOCOL_H */
