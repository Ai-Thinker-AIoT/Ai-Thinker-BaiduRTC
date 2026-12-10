/**
 * @file      blufi_protocol.c
 * @brief     BLUFI 配网协议解析实现
 * @author    Master-Yang
 * @date      2026-08-28
 * @version   1.0.0
 *
 * 协议帧按 type/subtype 分发：控制帧与数据帧经事件回调直调状态机，
 * 下行封装经发送回调。原平台事件队列（btc_transfer_context）由
 * 直调回调取代，深拷贝语义由状态机负责。
 */

#include <stdio.h>
#include <string.h>

#include "blufi_protocol.h"
#include "blufi_security.h"

static axk_blufi_event_cb_t s_evt_cb = NULL;
static axk_blufi_send_cb_t s_send_cb = NULL;

/**
 * @brief 注册协议事件与发送回调。
 */
void blufi_protocol_set_callbacks(axk_blufi_event_cb_t evt_cb,
                                  axk_blufi_send_cb_t send_cb)
{
    s_evt_cb = evt_cb;
    s_send_cb = send_cb;
}

/**
 * @brief 发送封装帧。
 */
int blufi_protocol_send(uint8_t type, const uint8_t *data, int len)
{
    if (s_send_cb == NULL) {
        return -1;
    }
    return s_send_cb(type, data, len);
}

/**
 * @brief 向状态机投递事件。
 */
static void post_event(const axk_blufi_evt_param_t *param)
{
    if (s_evt_cb != NULL) {
        s_evt_cb(param);
    }
}

/**
 * @brief BLUFI 协议帧解析入口。
 */
void blufi_protocol_handler(uint8_t type, uint8_t *data, int len)
{
    axk_blufi_evt_param_t param;

    memset(&param, 0, sizeof(param));

    switch (BLUFI_GET_TYPE(type)) {
    case BLUFI_TYPE_CTRL:
        switch (BLUFI_GET_SUBTYPE(type)) {
        case BLUFI_TYPE_CTRL_SUBTYPE_ACK:
            break;
        case BLUFI_TYPE_CTRL_SUBTYPE_SET_SEC_MODE:
            /* 安全模式选择由状态机维护 */
            break;
        case BLUFI_TYPE_CTRL_SUBTYPE_SET_WIFI_OPMODE:
            param.evt = AXK_BLUFI_EVENT_SET_WIFI_OPMODE;
            param.param.wifi_mode.op_mode = data[0];
            post_event(&param);
            break;
        case BLUFI_TYPE_CTRL_SUBTYPE_CONN_TO_AP:
            param.evt = AXK_BLUFI_EVENT_REQ_CONNECT_TO_AP;
            post_event(&param);
            break;
        case BLUFI_TYPE_CTRL_SUBTYPE_DISCONN_FROM_AP:
            param.evt = AXK_BLUFI_EVENT_REQ_DISCONNECT_FROM_AP;
            post_event(&param);
            break;
        case BLUFI_TYPE_CTRL_SUBTYPE_GET_WIFI_STATUS:
            param.evt = AXK_BLUFI_EVENT_GET_WIFI_STATUS;
            post_event(&param);
            break;
        case BLUFI_TYPE_CTRL_SUBTYPE_DEAUTHENTICATE_STA:
            param.evt = AXK_BLUFI_EVENT_DEAUTHENTICATE_STA;
            post_event(&param);
            break;
        case BLUFI_TYPE_CTRL_SUBTYPE_GET_VERSION: {
            uint8_t ver[2];
            ver[0] = BTC_BLUFI_GREAT_VER;
            ver[1] = BTC_BLUFI_SUB_VER;
            blufi_protocol_send(
                BLUFI_BUILD_TYPE(BLUFI_TYPE_DATA,
                                 BLUFI_TYPE_DATA_SUBTYPE_REPLY_VERSION),
                ver, sizeof(ver));
            break;
        }
        case BLUFI_TYPE_CTRL_SUBTYPE_DISCONNECT_BLE:
            param.evt = AXK_BLUFI_EVENT_RECV_SLAVE_DISCONNECT_BLE;
            post_event(&param);
            break;
        case BLUFI_TYPE_CTRL_SUBTYPE_GET_WIFI_LIST:
            param.evt = AXK_BLUFI_EVENT_GET_WIFI_LIST;
            post_event(&param);
            break;
        default:
            printf("%s Unknown Ctrl pkt %02x\r\n", __func__, type);
            break;
        }
        break;

    case BLUFI_TYPE_DATA:
        switch (BLUFI_GET_SUBTYPE(type)) {
        case BLUFI_TYPE_DATA_SUBTYPE_NEG: {
            uint8_t *output_data = NULL;
            int output_len = 0;
            bool need_free = false;

            blufi_dh_negotiate_data_handler(data, len, &output_data,
                                            &output_len, &need_free);
            if (output_data != NULL && output_len > 0) {
                blufi_protocol_send(
                    BLUFI_BUILD_TYPE(BLUFI_TYPE_DATA,
                                     BLUFI_TYPE_DATA_SUBTYPE_NEG),
                    output_data, output_len);
            }
            break;
        }
        case BLUFI_TYPE_DATA_SUBTYPE_STA_BSSID:
            param.evt = AXK_BLUFI_EVENT_RECV_STA_BSSID;
            memcpy(param.param.sta_bssid.bssid, data, 6);
            post_event(&param);
            break;
        case BLUFI_TYPE_DATA_SUBTYPE_STA_SSID:
            param.evt = AXK_BLUFI_EVENT_RECV_STA_SSID;
            param.param.str.data = data;
            param.param.str.len = len;
            post_event(&param);
            break;
        case BLUFI_TYPE_DATA_SUBTYPE_STA_PASSWD:
            param.evt = AXK_BLUFI_EVENT_RECV_STA_PASSWD;
            param.param.str.data = data;
            param.param.str.len = len;
            post_event(&param);
            break;
        case BLUFI_TYPE_DATA_SUBTYPE_SOFTAP_SSID:
        case BLUFI_TYPE_DATA_SUBTYPE_SOFTAP_PASSWD:
        case BLUFI_TYPE_DATA_SUBTYPE_USERNAME:
        case BLUFI_TYPE_DATA_SUBTYPE_CA:
        case BLUFI_TYPE_DATA_SUBTYPE_CLIENT_CERT:
        case BLUFI_TYPE_DATA_SUBTYPE_SERVER_CERT:
        case BLUFI_TYPE_DATA_SUBTYPE_CLIENT_PRIV_KEY:
        case BLUFI_TYPE_DATA_SUBTYPE_SERVER_PRIV_KEY:
        case BLUFI_TYPE_DATA_SUBTYPE_CUSTOM_DATA:
            param.evt = AXK_BLUFI_EVENT_RECV_CUSTOM_DATA;
            param.param.custom.data = data;
            param.param.custom.len = len;
            post_event(&param);
            break;
        default:
            printf("%s Unknown Data pkt %02x\r\n", __func__, type);
            break;
        }
        break;
    default:
        break;
    }
}
