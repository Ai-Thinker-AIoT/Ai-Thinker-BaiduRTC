/**
 * @file      blufi_main.c
 * @brief     BLUFI 配网状态机实现
 * @author    Master-Yang
 * @date      2026-08-28
 * @version   1.0.0
 *
 * BLUFI 协议封装/接收/上报（线缆协议兼容既定格式），配网状态机，
 * WiFi 连接编排。平台访问经 axk_hal_ble / axk_hal_wifi。
 * 事件经事件总线发布（MCP 渲染）。
 */

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <FreeRTOS.h>
#include <task.h>
#include <timers.h>
#include <semphr.h>

#include "blufi_main.h"
#include "blufi_protocol.h"
#include "blufi_security.h"
#include "axk_hal_ble.h"
#include "axk_hal_wifi.h"
#include "axk_config.h"
#include "axk_hal_random.h"
#include "axk_event.h"
#include "kv.h"
#include "axk_rtc_audio.h"
#include "axk_rtc_asr.h"
#include "axk_rtc_hw.h"
#include "axk_rtc_main.h"
#include "axk_rtc_cfg.h"
#include "prov_entry.h"
#include "webprov.h"
#include "axk_wifi_link.h"

/* OTA 任务入口（app/ota） */
extern void axk_start_vb6824_ota_task_if_needed(void);

/* hw.c：开机语音已触发标记 */
extern bool g_axk_boot_voice_done;

/* BLUFI 协议帧头（字段顺序与 BLUFI 规范一致：type/fc/seq/data_len） */
struct blufi_hdr {
    uint8_t type;
    uint8_t fc;
    uint8_t seq;
    uint8_t data_len;
    uint8_t data[];
};

#define BLUFI_FC_ENC          0x01
#define BLUFI_FC_CHECK        0x02
#define BLUFI_FC_DIR_E2P      0x04
#define BLUFI_FC_REQ_ACK      0x08
#define BLUFI_FC_FRAG         0x10
#define BLUFI_FC_IS_FRAG(fc)      ((fc) & BLUFI_FC_FRAG)
#define BLUFI_FC_IS_CHECK(fc)     ((fc) & BLUFI_FC_CHECK)
#define BLUFI_FC_IS_ENC(fc)       ((fc) & BLUFI_FC_ENC)
#define BLUFI_FC_IS_REQ_ACK(fc)   ((fc) & BLUFI_FC_REQ_ACK)

#define BLUFI_TYPE_IS_CTRL(type)       (BLUFI_GET_TYPE(type) == BLUFI_TYPE_CTRL)
#define BLUFI_TYPE_IS_DATA_NEG(type)   (BLUFI_GET_SUBTYPE(type) == BLUFI_TYPE_DATA_SUBTYPE_NEG)
#define BLUFI_TYPE_IS_DATA_ERROR_INFO(type) \
    (BLUFI_GET_SUBTYPE(type) == BLUFI_TYPE_DATA_SUBTYPE_ERROR_INFO)

#define BLUFI_CTRL_SEC_MODE_CHECK_MASK 0x10
#define BLUFI_DATA_SEC_MODE_CHECK_MASK 0x01
#define BLUFI_DATA_SEC_MODE_ENC_MASK   0x02

#define BLUFI_SERVICE_UUID  0xFFFF
#define BLUFI_CHAR_P2E_UUID 0xFF01
#define BLUFI_CHAR_E2P_UUID 0xFF02

#define BLUFI_FRAG_SIZE     (23 - (4 + 2 + 2 + 3))  /* 默认 MTU 23 - 预留 11 */

/* 扫描列表上限：blufi_scan_done 在 Wi-Fi 事件任务（event_loop，4 KB 栈）里
 * 执行，40 组结果（aps + records 约 3.6 KB）会压爆栈导致配网中重启。
 * 收到 16 组约 1.4 KB，保留约 1 KB 余量；16 组足够覆盖常见环境的目标 AP。 */
#define BLUFI_SCAN_AP_MAX   16

/* 配网状态 */
static bool s_ble_is_connected = false;
static uint8_t s_blufi_start = 0;
static blufi_config_t s_blufi_config;
/* BLUFI 环境 */
typedef struct {
    bool enabled;
    bool is_connected;
    uint8_t sec_mode;
    uint8_t frag_size;
    uint8_t send_seq;
    uint8_t recv_seq;
    int offset;
    int total_len;
    uint8_t *aggr_buf;
    struct {
        int (*encrypt_func)(uint8_t iv8, uint8_t *data, int len);
        int (*decrypt_func)(uint8_t iv8, uint8_t *data, int len);
        uint16_t (*checksum_func)(uint8_t iv8, uint8_t *data, int len);
    } cbs;
} blufi_env_t;

static blufi_env_t s_blufi_env;

/* 超时清理定时器（到点后投递事件，由事件任务执行收尾） */
static TimerHandle_t s_blufi_timeout_timer = NULL;

/* BLUFI 事件队列：协议解析在 HCI 线程完成，事件处理在独立任务执行，
 * 避免 WiFi 重操作（PSK 派生/使能/连接）压爆协议栈 HCI 线程的栈。 */
#define BLUFI_EVT_QUEUE_LEN 8
/* 事件载荷上限与自定义数据处理上限（json[256]）一致；
 * 缩小事件项堆占用，缓解配网运行期堆碎片导致的分配失败 */
#define BLUFI_EVT_MAX_PAYLOAD 256
/* 内部事件：配网 120s 超时收尾（非协议事件） */
#define BLUFI_EVT_TIMEOUT ((axk_blufi_evt_t)0xFE)
/* 内部事件：配网成功收尾（上报结果、落盘凭据、停止配网；非协议事件） */
#define BLUFI_EVT_FINALIZE ((axk_blufi_evt_t)0xFD)
/* 内部事件：广播降速（定时器到点后由事件任务执行；非协议事件） */
#define BLUFI_EVT_ADV_SLOWDOWN ((axk_blufi_evt_t)0xFC)

typedef struct {
    axk_blufi_evt_t evt;
    uint8_t op_mode;
    uint8_t bssid[6];
    uint16_t len;
    uint8_t data[BLUFI_EVT_MAX_PAYLOAD];
} blufi_evt_item_t;

static QueueHandle_t s_blufi_evt_q = NULL;
static TaskHandle_t s_blufi_evt_task = NULL;

/* 事件任务栈改静态：配网时 BLE/BLUFI 把运行期堆压到约 200 字节，
 * 扫描列表与协议发送的 malloc 会失败，手机侧表现为扫不到 AP。
 * 4 KB 静态栈从堆里移出，配网窗口的可用堆提高约 4 KB。 */
static StackType_t  s_blufi_evt_stack[1024] __attribute__((aligned(8)));
static StaticTask_t s_blufi_evt_tcb;

/* 广播快慢阶段 */
static TimerHandle_t s_blufi_adv_timer = NULL;
static axk_hal_ble_adv_data_t s_blufi_adv_data;
static int s_blufi_adv_data_len = 0;
static int s_blufi_rsp_data_len = 0;

/* GATT 连接句柄（当前仅单连接） */
static int s_gatt_conn_id = -1;

/* 前向声明 */
static void blufi_stop_internal(void);
static void blufi_wifi_got_ip(void);
static void blufi_finalize_sta_success(void);
static void blufi_scan_done(void);

/* 蓝牙配网层向 Wi-Fi 监督（axk_wifi_link）注册的接入钩子 */
static bool blufi_link_prov_active(void)
{
    return enbleBlufi;
}
static const axk_wifi_link_hooks_t s_link_hooks = {
    blufi_link_prov_active,
    blufi_wifi_got_ip,
    blufi_scan_done,
};

/* BLUFI 加密/校验回调接入 */
static int sec_encrypt(uint8_t iv8, uint8_t *data, int len)
{
    return blufi_aes_encrypt(iv8, data, len);
}

static int sec_decrypt(uint8_t iv8, uint8_t *data, int len)
{
    return blufi_aes_decrypt(iv8, data, len);
}

static uint16_t sec_checksum(uint8_t iv8, uint8_t *data, int len)
{
    return blufi_crc_checksum(iv8, data, len);
}

/**
 * @brief 通过 BLE 通知发送封装帧。
 */
static int blufi_transport_send(uint8_t *pkt, int pkt_len)
{
    if (s_gatt_conn_id < 0) {
        return -1;
    }
    return axk_hal_ble_notify_send(s_gatt_conn_id, BLUFI_CHAR_E2P_UUID,
                                   pkt, (uint16_t)pkt_len);
}

/**
 * @brief 发送 BLUFI 封装帧（分片 + 校验 + 加密）。
 */
static int blufi_send_encap(uint8_t type, uint8_t *data, int total_data_len)
{
    int remain_len = total_data_len;
    int ret;

    if (!s_blufi_env.is_connected) {
        return -1;
    }

    while (remain_len > 0) {
        struct blufi_hdr *hdr;
        int alloc_len;
        uint16_t checksum;

        if (remain_len > s_blufi_env.frag_size) {
            alloc_len = (int)sizeof(struct blufi_hdr) + 2 +
                        s_blufi_env.frag_size + 2;
            hdr = (struct blufi_hdr *)malloc((size_t)alloc_len);
            if (hdr == NULL) {
                return -1;
            }
            hdr->fc = 0;
            hdr->data_len = s_blufi_env.frag_size + 2;
            hdr->data[0] = remain_len & 0xff;
            hdr->data[1] = (remain_len >> 8) & 0xff;
            memcpy(hdr->data + 2, &data[total_data_len - remain_len],
                   s_blufi_env.frag_size);
            hdr->fc |= BLUFI_FC_FRAG;
        } else {
            alloc_len = (int)sizeof(struct blufi_hdr) + remain_len + 2;
            hdr = (struct blufi_hdr *)malloc((size_t)alloc_len);
            if (hdr == NULL) {
                return -1;
            }
            hdr->fc = 0;
            hdr->data_len = (uint8_t)remain_len;
            memcpy(hdr->data, &data[total_data_len - remain_len],
                   (size_t)remain_len);
        }

        hdr->type = type;
        hdr->fc |= BLUFI_FC_DIR_E2P;
        hdr->seq = s_blufi_env.send_seq++;

        if (BLUFI_TYPE_IS_CTRL(hdr->type)) {
            if ((s_blufi_env.sec_mode & BLUFI_CTRL_SEC_MODE_CHECK_MASK) &&
                s_blufi_env.cbs.checksum_func) {
                hdr->fc |= BLUFI_FC_CHECK;
                checksum = s_blufi_env.cbs.checksum_func(
                    hdr->seq, &hdr->seq, hdr->data_len + 2);
                memcpy(&hdr->data[hdr->data_len], &checksum, 2);
            }
        } else if (!BLUFI_TYPE_IS_DATA_NEG(hdr->type) &&
                   !BLUFI_TYPE_IS_DATA_ERROR_INFO(hdr->type)) {
            if ((s_blufi_env.sec_mode & BLUFI_DATA_SEC_MODE_CHECK_MASK) &&
                s_blufi_env.cbs.checksum_func) {
                hdr->fc |= BLUFI_FC_CHECK;
                checksum = s_blufi_env.cbs.checksum_func(
                    hdr->seq, &hdr->seq, hdr->data_len + 2);
                memcpy(&hdr->data[hdr->data_len], &checksum, 2);
            }
            if ((s_blufi_env.sec_mode & BLUFI_DATA_SEC_MODE_ENC_MASK) &&
                s_blufi_env.cbs.encrypt_func) {
                ret = s_blufi_env.cbs.encrypt_func(
                    hdr->seq, hdr->data, hdr->data_len);
                if (ret == hdr->data_len) {
                    hdr->fc |= BLUFI_FC_ENC;
                } else {
                    printf("%s encrypt error %d\r\n", __func__, ret);
                    free(hdr);
                    return -1;
                }
            }
        }

        if (hdr->fc & BLUFI_FC_FRAG) {
            remain_len -= (hdr->data_len - 2);
        } else {
            remain_len -= hdr->data_len;
        }

        blufi_transport_send((uint8_t *)hdr,
                             (int)sizeof(struct blufi_hdr) + hdr->data_len +
                                 ((hdr->fc & BLUFI_FC_CHECK) ? 2 : 0));
        free(hdr);
    }
    return 0;
}

/**
 * @brief 发送 ACK。
 */
static void blufi_send_ack(uint8_t seq)
{
    uint8_t type = BLUFI_BUILD_TYPE(BLUFI_TYPE_CTRL,
                                    BLUFI_TYPE_CTRL_SUBTYPE_ACK);
    uint8_t data = seq;

    blufi_send_encap(type, &data, 1);
}

/**
 * @brief 重置分片聚合缓冲。
 */
static void blufi_frag_reset(void)
{
    if (s_blufi_env.aggr_buf != NULL) {
        free(s_blufi_env.aggr_buf);
        s_blufi_env.aggr_buf = NULL;
    }
    s_blufi_env.offset = 0;
    s_blufi_env.total_len = 0;
}

/* 协议错误码：取值与厂商协议一致（_blufi_error_state_t） */
#define BLUFI_ERR_SEQUENCE_ERROR 0x00
#define BLUFI_ERR_CHECKSUM_ERROR 0x01
#define BLUFI_ERR_DECRYPT_ERROR  0x02

/**
 * @brief 向对端上报协议错误。
 *
 * 手机端依赖该上报重置收发序号并重发：收不到错误码时只会停在原地等待
 * （表现为"重新配网一直不成功"），故序号/解密/校验失败都必须上报。
 */
static void blufi_send_error_info(uint8_t state)
{
    uint8_t type = BLUFI_BUILD_TYPE(BLUFI_TYPE_DATA,
                                    BLUFI_TYPE_DATA_SUBTYPE_ERROR_INFO);
    uint8_t payload = state;

    (void)blufi_send_encap(type, &payload, 1);
}

/**
 * @brief 接收 BLUFI 帧：解密/校验/分片聚合/分发。
 */
static void blufi_recv_handler(uint8_t *data, int len)
{
    struct blufi_hdr *hdr = (struct blufi_hdr *)data;
    uint16_t checksum;
    uint16_t checksum_pkt;
    int ret;

    (void)len;
    if (hdr->seq != s_blufi_env.recv_seq &&
        hdr->seq != s_blufi_env.recv_seq + 1) {
        printf("%s seq %d is not expect %d\r\n", __func__, hdr->seq,
               s_blufi_env.recv_seq);
        blufi_send_error_info(BLUFI_ERR_SEQUENCE_ERROR);
        blufi_frag_reset();
        return;
    }
    s_blufi_env.recv_seq++;

    /* 解密 */
    if (BLUFI_FC_IS_ENC(hdr->fc) && s_blufi_env.cbs.decrypt_func) {
        ret = s_blufi_env.cbs.decrypt_func(hdr->seq, hdr->data,
                                           hdr->data_len);
        if (ret != hdr->data_len) {
            printf("%s decrypt error %d\r\n", __func__, ret);
            blufi_send_error_info(BLUFI_ERR_DECRYPT_ERROR);
            blufi_frag_reset();
            return;
        }
    }

    /* 校验 */
    if (BLUFI_FC_IS_CHECK(hdr->fc) && s_blufi_env.cbs.checksum_func) {
        checksum = s_blufi_env.cbs.checksum_func(
            hdr->seq, &hdr->seq, hdr->data_len + 2);
        checksum_pkt = hdr->data[hdr->data_len] |
                       (((uint16_t)hdr->data[hdr->data_len + 1]) << 8);
        if (checksum != checksum_pkt) {
            printf("%s checksum error\r\n", __func__);
            blufi_send_error_info(BLUFI_ERR_CHECKSUM_ERROR);
            blufi_frag_reset();
            return;
        }
    }

    if (BLUFI_FC_IS_REQ_ACK(hdr->fc)) {
        blufi_send_ack(hdr->seq);
    }

    if (BLUFI_FC_IS_FRAG(hdr->fc)) {
        if (s_blufi_env.offset == 0) {
            s_blufi_env.total_len = hdr->data[0] |
                                    (((uint16_t)hdr->data[1]) << 8);
            s_blufi_env.aggr_buf = (uint8_t *)malloc(
                (size_t)s_blufi_env.total_len);
            if (s_blufi_env.aggr_buf == NULL) {
                printf("%s no mem, len %d\r\n", __func__,
                       s_blufi_env.total_len);
                return;
            }
        }
        if (s_blufi_env.offset + hdr->data_len - 2 <=
            s_blufi_env.total_len) {
            memcpy(s_blufi_env.aggr_buf + s_blufi_env.offset,
                   hdr->data + 2, hdr->data_len - 2);
            s_blufi_env.offset += (hdr->data_len - 2);
        } else {
            blufi_frag_reset();
            return;
        }
    } else {
        if (s_blufi_env.offset > 0) {
            memcpy(s_blufi_env.aggr_buf + s_blufi_env.offset, hdr->data,
                   hdr->data_len);
            blufi_protocol_handler(hdr->type, s_blufi_env.aggr_buf,
                                   s_blufi_env.total_len);
            blufi_frag_reset();
        } else {
            blufi_protocol_handler(hdr->type, hdr->data, hdr->data_len);
        }
    }
}

/**
 * @brief 发送 WiFi 连接状态上报。
 */
static void blufi_send_wifi_conn_report(uint8_t opmode,
                                        axk_blufi_sta_conn_state_t state,
                                        uint8_t softap_conn_num,
                                        axk_blufi_extra_info_t *info)
{
    uint8_t type = BLUFI_BUILD_TYPE(BLUFI_TYPE_DATA,
                                    BLUFI_TYPE_DATA_SUBTYPE_WIFI_REP);
    uint8_t *data;
    uint8_t *p;
    int data_len;
    int extra_len = 0;

    if (info) {
        if (info->sta_bssid_set) extra_len += 6 + 2;
        if (info->sta_ssid) extra_len += info->sta_ssid_len + 2;
        if (info->sta_passwd) extra_len += info->sta_passwd_len + 2;
        if (info->softap_ssid) extra_len += info->softap_ssid_len + 2;
        if (info->softap_passwd) extra_len += info->softap_passwd_len + 2;
        if (info->softap_authmode_set) extra_len += 1 + 2;
        if (info->softap_max_conn_num_set) extra_len += 1 + 2;
        if (info->softap_channel_set) extra_len += 1 + 2;
    }

    data_len = 3 + extra_len;
    p = data = (uint8_t *)malloc((size_t)data_len);
    if (data == NULL) {
        return;
    }
    *p++ = opmode;
    *p++ = (uint8_t)state;
    *p++ = softap_conn_num;

    if (info) {
        if (info->sta_bssid_set) {
            *p++ = BLUFI_TYPE_DATA_SUBTYPE_STA_BSSID;
            *p++ = 6;
            memcpy(p, info->sta_bssid, 6);
            p += 6;
        }
        if (info->sta_ssid) {
            *p++ = BLUFI_TYPE_DATA_SUBTYPE_STA_SSID;
            *p++ = (uint8_t)info->sta_ssid_len;
            memcpy(p, info->sta_ssid, (size_t)info->sta_ssid_len);
            p += info->sta_ssid_len;
        }
        if (info->sta_passwd) {
            *p++ = BLUFI_TYPE_DATA_SUBTYPE_STA_PASSWD;
            *p++ = (uint8_t)info->sta_passwd_len;
            memcpy(p, info->sta_passwd, (size_t)info->sta_passwd_len);
            p += info->sta_passwd_len;
        }
        if (info->softap_ssid) {
            *p++ = BLUFI_TYPE_DATA_SUBTYPE_SOFTAP_SSID;
            *p++ = (uint8_t)info->softap_ssid_len;
            memcpy(p, info->softap_ssid, (size_t)info->softap_ssid_len);
            p += info->softap_ssid_len;
        }
        if (info->softap_passwd) {
            *p++ = BLUFI_TYPE_DATA_SUBTYPE_SOFTAP_PASSWD;
            *p++ = (uint8_t)info->softap_passwd_len;
            memcpy(p, info->softap_passwd, (size_t)info->softap_passwd_len);
            p += info->softap_passwd_len;
        }
        if (info->softap_authmode_set) {
            *p++ = BLUFI_TYPE_DATA_SUBTYPE_SOFTAP_AUTH_MODE;
            *p++ = 1;
            *p++ = info->softap_authmode;
        }
        if (info->softap_max_conn_num_set) {
            *p++ = BLUFI_TYPE_DATA_SUBTYPE_SOFTAP_MAX_CONN_NUM;
            *p++ = 1;
            *p++ = info->softap_max_conn_num;
        }
        if (info->softap_channel_set) {
            *p++ = BLUFI_TYPE_DATA_SUBTYPE_SOFTAP_CHANNEL;
            *p++ = 1;
            *p++ = info->softap_channel;
        }
    }

    blufi_send_encap(type, data, data_len);
    free(data);
}

/**
 * @brief 发送 WiFi 扫描列表。
 */
static void blufi_send_wifi_list(uint16_t ap_count, _blufi_ap_record_t *list)
{
    uint8_t type = BLUFI_BUILD_TYPE(BLUFI_TYPE_DATA,
                                    BLUFI_TYPE_DATA_SUBTYPE_WIFI_LIST);
    uint8_t *data;
    uint8_t *p;
    int data_len = 0;
    uint16_t i;

    for (i = 0; i < ap_count; i++) {
        data_len += (int)strlen(list[i].ssid) + 2;
    }
    data = (uint8_t *)malloc((size_t)data_len);
    if (data == NULL) {
        return;
    }
    p = data;
    for (i = 0; i < ap_count; i++) {
        uint8_t len = (uint8_t)strlen(list[i].ssid);
        *p++ = len + 1;
        *p++ = (uint8_t)list[i].rssi;
        memcpy(p, list[i].ssid, len);
        p += len;
    }
    blufi_send_encap(type, data, (int)(p - data));
    free(data);
}

/**
 * @brief 发送自定义数据回显。
 */
static void blufi_send_custom_data(const uint8_t *value, int value_len)
{
    uint8_t type = BLUFI_BUILD_TYPE(BLUFI_TYPE_DATA,
                                    BLUFI_TYPE_DATA_SUBTYPE_CUSTOM_DATA);
    uint8_t *data;

    if (value == NULL || value_len <= 0) {
        return;
    }
    data = (uint8_t *)malloc((size_t)value_len);
    if (data == NULL) {
        return;
    }
    memcpy(data, value, (size_t)value_len);
    blufi_send_encap(type, data, value_len);
    free(data);
}

/**
 * @brief 广播降速：停广播后用更慢的间隔重新开播。
 *
 * 必须在 BLUFI 事件任务中执行：广播开关会经协议栈下发 HCI 命令，而协议栈
 * 禁止在定时器服务任务中发起 HCI 命令。
 */
static void blufi_adv_slowdown_apply(void)
{
    axk_hal_ble_adv_param_t slow_param;

    axk_hal_ble_adv_stop();
    memset(&slow_param, 0, sizeof(slow_param));
    slow_param.adv_int_max = 32;
    slow_param.adv_int_min = 32;
    slow_param.channel_map = 7;
    s_blufi_adv_data.data_len = (uint8_t)s_blufi_adv_data_len;
    s_blufi_adv_data.rsp_len = (uint8_t)s_blufi_rsp_data_len;
    axk_hal_ble_adv_start(&slow_param, &s_blufi_adv_data);
}

/**
 * @brief 广播降速定时器回调（30 秒后切慢速）。
 *
 * 回调运行在定时器服务任务，只投递事件，由事件任务执行广播开关。
 */
static void blufi_adv_slowdown_cb(TimerHandle_t xTimer)
{
    blufi_evt_item_t *item;

    (void)xTimer;
    if (s_blufi_evt_q == NULL) {
        return;
    }
    item = (blufi_evt_item_t *)malloc(sizeof(blufi_evt_item_t));
    if (item == NULL) {
        return;
    }
    memset(item, 0, sizeof(*item));
    item->evt = BLUFI_EVT_ADV_SLOWDOWN;
    if (xQueueSend(s_blufi_evt_q, &item, 0) != pdPASS) {
        free(item);
    }
}

/**
 * @brief 启动 BLUFI 广播（设备名进 scan response，服务 UUID 进 adv data）。
 */
static void blufi_adv_start(void)
{
    uint8_t adv_data[37] = {0};
    uint8_t rsp_data[37] = {0};
    axk_hal_ble_adv_data_t data;
    axk_hal_ble_adv_param_t adv_param;
    uint8_t mac[6] = {0};
    uint16_t blufiname_len = 0;
    uint8_t offset = 0;

    memset(&data, 0, sizeof(data));
    memset(&adv_param, 0, sizeof(adv_param));
    adv_param.adv_int_max = 20;
    adv_param.adv_int_min = 16;
    adv_param.channel_map = 7;

    axk_hal_wifi_get_mac(mac);

    if (s_blufi_config.ble.blufiname[0] != 0) {
        blufiname_len = (uint16_t)strlen(s_blufi_config.ble.blufiname);
        rsp_data[0] = (uint8_t)(blufiname_len + 1);
        rsp_data[1] = 0x09;
        memcpy(&rsp_data[2], s_blufi_config.ble.blufiname, blufiname_len);
    } else {
        char name[30] = {0};
        snprintf(name, sizeof(name), "%s_%02X%02X%02X%02X%02X%02X",
                 PRODUCT_NAME, mac[0], mac[1], mac[2],
                 mac[3], mac[4], mac[5]);
        blufiname_len = (uint16_t)strlen(name);
        rsp_data[0] = (uint8_t)(blufiname_len + 1);
        rsp_data[1] = 0x09;
        memcpy(&rsp_data[2], name, blufiname_len);
    }

    adv_data[offset++] = 2;
    adv_data[offset++] = 0x01;
    adv_data[offset++] = 0x06;
    adv_data[offset++] = 2;
    adv_data[offset++] = 0x0A;
    adv_data[offset++] = 0x03;
    adv_data[offset++] = 3;
    adv_data[offset++] = 0x03;
    adv_data[offset++] = 0xFF;
    adv_data[offset++] = 0xFF;

    memcpy(data.data, adv_data, offset);
    memcpy(data.rsp, rsp_data, blufiname_len + 2);
    data.data_len = offset;
    data.rsp_len = (uint8_t)(blufiname_len + 2);

    s_blufi_adv_data = data;
    s_blufi_adv_data_len = offset;
    s_blufi_rsp_data_len = blufiname_len + 2;

    if (s_blufi_adv_timer == NULL) {
        s_blufi_adv_timer = xTimerCreate(
            "blufi_adv", pdMS_TO_TICKS(30000), pdFALSE, NULL,
            blufi_adv_slowdown_cb);
    }
    if (s_blufi_adv_timer != NULL) {
        xTimerStart(s_blufi_adv_timer, 0);
    }

    axk_hal_ble_adv_start(&adv_param, &data);
}

/**
 * @brief 停止 BLUFI 广播。
 */
static void blufi_adv_stop(void)
{
    if (s_blufi_adv_timer != NULL) {
        xTimerDelete(s_blufi_adv_timer, 0);
        s_blufi_adv_timer = NULL;
    }
    axk_hal_ble_adv_stop();
}

/* BLE 写回调：BLUFI 协议帧入口 */
static int blufi_gatt_write_cb(int conn_id, const uint8_t *data,
                               uint16_t len, void *arg)
{
    (void)arg;
    s_gatt_conn_id = conn_id;
    blufi_recv_handler((uint8_t *)data, len);
    return 0;
}

/* BLUFI GATT 服务表（0xFFFF / FF01 WRITE / FF02 NOTIFY） */
static axk_hal_ble_char_t s_blufi_chars[2];
static axk_hal_ble_svc_t s_blufi_svc;

/**
 * @brief 注册 BLUFI GATT 服务。
 */
static int blufi_gatt_register(void)
{
    memset(s_blufi_chars, 0, sizeof(s_blufi_chars));
    s_blufi_chars[0].uuid = BLUFI_CHAR_P2E_UUID;
    s_blufi_chars[0].props = AXK_HAL_BLE_CHRC_WRITE;
    s_blufi_chars[0].perms = AXK_HAL_BLE_PERM_WRITE;
    s_blufi_chars[0].write_cb = blufi_gatt_write_cb;
    s_blufi_chars[1].uuid = BLUFI_CHAR_E2P_UUID;
    s_blufi_chars[1].props = AXK_HAL_BLE_CHRC_NOTIFY;
    s_blufi_chars[1].perms = AXK_HAL_BLE_PERM_READ;

    s_blufi_svc.uuid = BLUFI_SERVICE_UUID;
    s_blufi_svc.chars = s_blufi_chars;
    s_blufi_svc.char_count = 2;
    return axk_hal_ble_gatt_register(&s_blufi_svc);
}

/**
 * @brief BLE 事件回调（hal）：驱动配网状态机。
 */
static void ble_evt_cb(const axk_hal_ble_evt_info_t *info, void *arg)
{
    (void)arg;
    switch (info->evt) {
    case AXK_HAL_BLE_EVT_CONNECTED:
        s_ble_is_connected = true;
        s_gatt_conn_id = info->conn_id;
        /* 新连接重置收发序号，避免跨会话残留导致首帧被拒 */
        s_blufi_env.recv_seq = 0;
        s_blufi_env.send_seq = 0;
        blufi_adv_stop();
        blufi_security_init();
        s_blufi_env.is_connected = true;
        break;
    case AXK_HAL_BLE_EVT_DISCONNECTED:
        s_ble_is_connected = false;
        s_gatt_conn_id = -1;
        blufi_security_deinit();
        s_blufi_env.is_connected = false;
        if (s_blufi_env.enabled) {
            blufi_adv_start();
        }
        break;
    case AXK_HAL_BLE_EVT_MTU_UPDATED:
        /* MTU 协商后按对端能力更新分片大小，保证后续大帧可正常拆分 */
        if (info->mtu > 0) {
            uint16_t mtu = (info->mtu < 255) ? info->mtu : 255;
            s_blufi_env.frag_size = (uint8_t)(mtu - 11);
        }
        break;
    }
}

/**
 * @brief WiFi 扫描完成：取结果并发送列表。
 */
static void blufi_scan_done(void)
{
    axk_hal_wifi_ap_t aps[BLUFI_SCAN_AP_MAX];
    _blufi_ap_record_t records[BLUFI_SCAN_AP_MAX];
    int n;
    int i;

    n = axk_hal_wifi_scan_get_results(aps, BLUFI_SCAN_AP_MAX);
    if (n < 0) {
        return;
    }
    for (i = 0; i < n; i++) {
        memset(records[i].ssid, 0, sizeof(records[i].ssid));
        strncpy(records[i].ssid, aps[i].ssid, sizeof(records[i].ssid) - 1);
        records[i].rssi = aps[i].rssi;
    }
    if (s_ble_is_connected) {
        blufi_send_wifi_list((uint16_t)n, records);
    }
}

/**
 * @brief 解析服务器 URL（配网自定义数据）。
 */
static int server_url_parse(const char *url, char *host, char *port)
{
    const char *start = url;
    const char *colon;

    if (!strncmp(url, "http://", 7)) {
        start += 7;
    } else if (!strncmp(url, "https://", 8)) {
        start += 8;
    }
    colon = strchr(start, ':');
    if (colon != NULL) {
        size_t hlen = (size_t)(colon - start);
        strncpy(host, start, hlen);
        host[hlen] = '\0';
        strcpy(port, colon + 1);
    } else {
        strcpy(host, start);
        strcpy(port, "443");
    }
    return 0;
}

/**
 * @brief 从 JSON 解析 serverUrl 字段。
 */
static int parse_json_server_url(const char *json, char *url)
{
    const char *key = "\"serverUrl\":";
    const char *start = strstr(json, key);
    const char *end;

    if (start == NULL) {
        return -1;
    }
    start += strlen(key);
    while (*start == ' ' || *start == '"') {
        start++;
    }
    end = start;
    while (*end && *end != '"') {
        end++;
    }
    if (end - start >= 128) {
        return -1;
    }
    strncpy(url, start, (size_t)(end - start));
    url[end - start] = '\0';
    return 0;
}

/**
 * @brief 处理配网自定义数据：解析并保存服务器地址。
 */
static void netcfg_custom_data_handle(const uint8_t *data, int length)
{
    char json[256];
    char srv_url[128];
    char host[64];
    char port[16];

    if (data == NULL || length <= 0 || length >= (int)sizeof(json)) {
        return;
    }
    memcpy(json, data, (size_t)length);
    json[length] = '\0';

    if (parse_json_server_url(json, srv_url) != 0) {
        return;
    }
    if (server_url_parse(srv_url, host, port) != 0) {
        return;
    }
    ef_set_str(SERVER_HOST, host);
    ef_set_str(SERVER_PORT, port);
}

/**
 * @brief BLUFI 事件处理（独立任务上下文）：配网状态机。
 */
static void blufi_proto_evt_exec(const blufi_evt_item_t *item)
{
    switch (item->evt) {
    case AXK_BLUFI_EVENT_SET_WIFI_OPMODE:
        s_blufi_config.cwmode = item->op_mode;
        break;
    case AXK_BLUFI_EVENT_REQ_CONNECT_TO_AP:
        axk_hal_wifi_sta_connect(
            s_blufi_config.sta.cwjap_param.ssid,
            s_blufi_config.sta.cwjap_param.pwd[0]
                ? s_blufi_config.sta.cwjap_param.pwd : NULL);
        s_blufi_config.sta.state = 3; /* BLUFI_WIFI_STATE_CONNECTING */
        break;
    case AXK_BLUFI_EVENT_REQ_DISCONNECT_FROM_AP:
        axk_hal_wifi_sta_disconnect();
        break;
    case AXK_BLUFI_EVENT_GET_WIFI_STATUS: {
        axk_blufi_extra_info_t info;

        if (g_wifi_sta_is_connected) {
            memset(&info, 0, sizeof(info));
            memcpy(info.sta_bssid, s_blufi_config.sta.cwjap_param.bssid, 6);
            info.sta_bssid_set = true;
            info.sta_ssid = (uint8_t *)s_blufi_config.sta.cwjap_param.ssid;
            info.sta_ssid_len = (int)strlen(
                s_blufi_config.sta.cwjap_param.ssid);
            blufi_send_wifi_conn_report(s_blufi_config.cwmode,
                                        _BLUFI_STA_CONN_SUCCESS, 0, &info);
        } else {
            blufi_send_wifi_conn_report(s_blufi_config.cwmode,
                                        _BLUFI_STA_CONN_FAIL, 0, NULL);
        }
        break;
    }
    case AXK_BLUFI_EVENT_RECV_SLAVE_DISCONNECT_BLE:
        axk_hal_ble_disconnect(s_gatt_conn_id);
        break;
    case AXK_BLUFI_EVENT_RECV_STA_BSSID:
        memcpy(s_blufi_config.sta.cwjap_param.bssid, item->bssid, 6);
        break;
    case AXK_BLUFI_EVENT_RECV_STA_SSID:
        memset(s_blufi_config.sta.cwjap_param.ssid, 0, 33);
        strncpy(s_blufi_config.sta.cwjap_param.ssid,
                (const char *)item->data, (size_t)item->len);
        /* 本次配网凭据只暂存内存：待联网取得 IP、凭据被确认有效后再写入
         * 存储，密码输入错误时不会把未经验证的凭据持久化下来 */
        break;
    case AXK_BLUFI_EVENT_RECV_STA_PASSWD:
        memset(s_blufi_config.sta.cwjap_param.pwd, 0, 64);
        strncpy(s_blufi_config.sta.cwjap_param.pwd,
                (const char *)item->data, (size_t)item->len);
        /* 仅暂存内存，联网成功时与 SSID 一并落盘 */
        break;
    case AXK_BLUFI_EVENT_GET_WIFI_LIST:
        axk_hal_wifi_scan_start();
        break;
    case AXK_BLUFI_EVENT_RECV_CUSTOM_DATA:
        blufi_send_custom_data(item->data, (int)item->len);
        netcfg_custom_data_handle(item->data, (int)item->len);
        break;
    default:
        break;
    }
}

/**
 * @brief BLUFI 协议事件回调（HCI 线程上下文）：深拷贝入队。
 */
static int blufi_proto_evt_cb(const axk_blufi_evt_param_t *param)
{
    blufi_evt_item_t *item;
    int n;

    if (s_blufi_evt_q == NULL) {
        return -1;
    }
    item = (blufi_evt_item_t *)malloc(sizeof(blufi_evt_item_t));
    if (item == NULL) {
        return -1;
    }
    memset(item, 0, sizeof(*item));
    item->evt = param->evt;
    switch (param->evt) {
    case AXK_BLUFI_EVENT_SET_WIFI_OPMODE:
        item->op_mode = param->param.wifi_mode.op_mode;
        break;
    case AXK_BLUFI_EVENT_RECV_STA_BSSID:
        memcpy(item->bssid, param->param.sta_bssid.bssid, 6);
        break;
    case AXK_BLUFI_EVENT_RECV_STA_SSID:
    case AXK_BLUFI_EVENT_RECV_STA_PASSWD:
    case AXK_BLUFI_EVENT_RECV_SOFTAP_SSID:
    case AXK_BLUFI_EVENT_RECV_SOFTAP_PASSWD:
        n = param->param.str.len;
        if (n > (int)sizeof(item->data)) {
            n = (int)sizeof(item->data);
        }
        item->len = (uint16_t)n;
        memcpy(item->data, param->param.str.data, (size_t)n);
        break;
    case AXK_BLUFI_EVENT_RECV_CUSTOM_DATA:
        n = param->param.custom.len;
        if (n > (int)sizeof(item->data)) {
            n = (int)sizeof(item->data);
        }
        item->len = (uint16_t)n;
        memcpy(item->data, param->param.custom.data, (size_t)n);
        break;
    default:
        break;
    }
    if (xQueueSend(s_blufi_evt_q, &item, 0) != pdPASS) {
        free(item);
        return -1;
    }
    return 0;
}

/**
 * @brief BLUFI 下行发送（协议封装帧 → BLE 通知）。
 */
static int blufi_proto_send_cb(uint8_t type, const uint8_t *data, int len)
{
    return blufi_send_encap(type, (uint8_t *)data, len);
}

/**
 * @brief BLUFI 事件处理任务：从队列取事件并执行配网状态机。
 */
static void blufi_evt_task_entry(void *arg)
{
    (void)arg;
    blufi_evt_item_t *item;

    for (;;) {
        if (xQueueReceive(s_blufi_evt_q, &item, portMAX_DELAY) != pdPASS) {
            continue;
        }
        if (item->evt == BLUFI_EVT_TIMEOUT) {
            free(item);
            printf("[BLUFI] auto-exit done\r\n");
            blufi_stop_internal();
            break;  /* blufi_stop_internal 会删除本任务，不应返回 */
        }
        if (item->evt == BLUFI_EVT_FINALIZE) {
            free(item);
            blufi_finalize_sta_success();
            break;  /* 收尾会删除本任务，不应返回 */
        }
        if (item->evt == BLUFI_EVT_ADV_SLOWDOWN) {
            free(item);
            blufi_adv_slowdown_apply();
            continue;
        }
        /* 手机每次扫描/写数据/握手都续期：120s 按"最近一次交互"计时，
         * 而不是从 BLUFI 启动固定计时。否则手动选网和输入密码可能超过 120s，
         * 定时器在连接前触发，小程序显示配网超时。 */
        if (s_blufi_timeout_timer != NULL) {
            xTimerReset(s_blufi_timeout_timer, 0);
        }
        blufi_proto_evt_exec(item);
        free(item);
    }
}

/**
 * @brief 120s 超时回调。
 */
static void blufi_timeout_cb(TimerHandle_t xTimer)
{
    blufi_evt_item_t *item;

    (void)xTimer;
    if (!s_blufi_start) {
        return;
    }
    printf("[BLUFI] 120s timeout, auto-exit\r\n");
    /* 定时器上下文仅投递事件，收尾工作交给事件任务执行 */
    item = (blufi_evt_item_t *)malloc(sizeof(blufi_evt_item_t));
    if (item != NULL) {
        memset(item, 0, sizeof(*item));
        item->evt = BLUFI_EVT_TIMEOUT;
        if (xQueueSend(s_blufi_evt_q, &item, 0) != pdPASS) {
            free(item);
        }
    }
}

/**
 * @brief 停止 BLUFI：释放 BLE 资源并恢复 WiFi 自动连接。
 */
static void blufi_stop_internal(void)
{
    blufi_evt_item_t *evt_item;
    TaskHandle_t evt_task;

    /* 先复位配网入口状态：收尾过程中的每一步若异常，后续配网仍能重新启动，
     * 不会因启动标志残留而停留在"已启动"状态、不再开广播。 */
    s_blufi_start = 0;
    s_blufi_env.enabled = false;

    if (s_blufi_timeout_timer != NULL) {
        xTimerDelete(s_blufi_timeout_timer, 0);
        s_blufi_timeout_timer = NULL;
    }
    /* 丢弃并释放未处理事件，避免跨会话残留 */
    while (xQueueReceive(s_blufi_evt_q, &evt_item, 0) == pdPASS) {
        free(evt_item);
    }
    axk_hal_ble_disconnect_all();
    blufi_frag_reset();
    axk_hal_ble_gatt_unregister();
    blufi_adv_stop();
    axk_hal_ble_deinit();
    s_blufi_env.is_connected = false;
    axk_hal_wifi_sta_autoconnect(true);
    enbleBlufi = false;

    /* 释放事件任务（含超时收尾职责），下次配网重建，回收 8KB 栈 */
    evt_task = s_blufi_evt_task;
    s_blufi_evt_task = NULL;
    if (evt_task != NULL) {
        vTaskDelete(evt_task);
    }
}

/**
 * @brief 查询配网是否已在进行（供语音指令路径判重）。
 */
bool axk_blufi_is_active(void)
{
    return s_blufi_start != 0;
}

/**
 * @brief 启动 BLUFI 配网。
 */
int axk_blufi_start(void)
{
    blufi_evt_item_t *evt_item;

    if (s_blufi_start) {
        return 0;
    }
    s_blufi_start = 1;
    /* 统一置配网标记：保证任何启动路径下配网成功都会落盘配置 */
    enbleBlufi = true;
    /* 蓝牙配网接管联网流程：向 Wi-Fi 监督注册接入钩子，并复位重连监督
     * （解除武装 + 清零失败计数），避免与配网连接互相打断，
     * 使新凭据拥有完整的重连次数 */
    axk_wifi_link_set_hooks(&s_link_hooks);
    axk_wifi_link_retry_reset();

    /* 安全回调接入 + 协议回调接线 */
    s_blufi_env.cbs.encrypt_func = sec_encrypt;
    s_blufi_env.cbs.decrypt_func = sec_decrypt;
    s_blufi_env.cbs.checksum_func = sec_checksum;
    s_blufi_env.frag_size = (uint8_t)BLUFI_FRAG_SIZE;
    s_blufi_env.recv_seq = 0;
    s_blufi_env.send_seq = 0;
    blufi_protocol_set_callbacks(blufi_proto_evt_cb, blufi_proto_send_cb);

    if (s_blufi_evt_q == NULL) {
        s_blufi_evt_q = xQueueCreate(BLUFI_EVT_QUEUE_LEN,
                                     sizeof(blufi_evt_item_t *));
    }
    if (s_blufi_evt_q != NULL) {
        /* 丢弃遗留事件：收尾事件在无消费者时会积压，若留到本次配网启动
         * 才被取出，配网会在启动瞬间被收尾结束 */
        while (xQueueReceive(s_blufi_evt_q, &evt_item, 0) == pdPASS) {
            free(evt_item);
        }
    }
    if (s_blufi_evt_task == NULL && s_blufi_evt_q != NULL) {
        /* 事件处理链（WiFi 连接/协议解析）在旧固件 512 words 的 HCI
         * 线程栈上即可运行，这里取 1024 words 保留 2 倍余量。
         * 栈改静态分配：配网窗口堆仅约 200 字节，扫描列表/协议发送的
         * malloc 会失败；静态栈把 4 KB 从堆里移出。 */
        s_blufi_evt_task = xTaskCreateStatic(blufi_evt_task_entry, "blufi_evt",
                                             1024, NULL, 10,
                                             s_blufi_evt_stack,
                                             &s_blufi_evt_tcb);
    }

    axk_wifi_link_publish_status("4.NetCFG");
    axk_hal_wifi_sta_autoconnect(false);
    axk_hal_wifi_sta_disconnect();

    /* BLE 初始化 + GATT 注册 + 事件订阅 */
    if (axk_hal_ble_init(ble_evt_cb, NULL) != 0) {
        return -1;
    }
    if (blufi_gatt_register() != 0) {
        axk_hal_ble_deinit();
        return -1;
    }
    s_blufi_env.enabled = true;
    blufi_adv_start();

    s_blufi_timeout_timer = xTimerCreate("blufi_to",
                                         pdMS_TO_TICKS(120000),
                                         pdFALSE, NULL,
                                         blufi_timeout_cb);
    if (s_blufi_timeout_timer != NULL) {
        xTimerStart(s_blufi_timeout_timer, 0);
    }

    return 0;
}

/**
 * @brief 停止 BLUFI 配网。
 */
void axk_blufi_stop(void)
{
    blufi_stop_internal();
}

/**
 * @brief 配网成功收尾：上报结果、落盘凭据并停止配网。
 *
 * 本函数在 BLUFI 事件任务中执行（见 blufi_wifi_got_ip 的投递说明），
 * 结尾会删除本任务，函数返回后不应再有语句依赖本任务存在。
 */
static void blufi_finalize_sta_success(void)
{
    axk_blufi_extra_info_t info;

    /* 先解除配网模式标记：服务器连接不应等待 BLE 收尾完成
     * （收尾涉及协议栈去初始化，耗时不可控） */
    enbleBlufi = false;

    memset(&info, 0, sizeof(info));
    memcpy(info.sta_bssid, s_blufi_config.sta.cwjap_param.bssid, 6);
    info.sta_bssid_set = true;
    info.sta_ssid = (uint8_t *)s_blufi_config.sta.cwjap_param.ssid;
    info.sta_ssid_len = (int)strlen(s_blufi_config.sta.cwjap_param.ssid);
    blufi_send_wifi_conn_report(s_blufi_config.cwmode,
                                _BLUFI_STA_CONN_SUCCESS, 0, &info);

    info.sta_passwd = (uint8_t *)s_blufi_config.sta.cwjap_param.pwd;
    info.sta_passwd_len = (int)strlen(s_blufi_config.sta.cwjap_param.pwd);
    /* 取得 IP 说明本次凭据有效，此时才写入存储；失败路径不写入，
     * 存储中保留上一次验证成功的凭据 */
    ef_set_str(ssid_key, (char *)info.sta_ssid);
    if (info.sta_passwd_len > 0) {
        ef_set_str(pwd_key, (char *)info.sta_passwd);
    } else {
        axk_ef_del_key(pwd_key);
    }

    /* 配网结束后的常规动作先执行：axk_blufi_stop() 会删除本任务。
     * WiFi OTA 由连接管理在配网收尾后按冷却窗口触发；这里只保留语音模组
     * 本地升级任务。 */
    axk_start_vb6824_ota_task_if_needed();

    vTaskDelay(pdMS_TO_TICKS(200));
    s_blufi_config.cwmode = 1; /* WIFIMODE_STA */
    axk_blufi_stop();
}

/**
 * @brief WiFi 获取 IP：投递配网成功收尾事件。
 *
 * 本函数运行在 WiFi 事件回调上下文，收尾动作含 Flash 写入与 BLE 去初始化，
 * 在此同步执行会占住整个 WiFi 事件链路（连接就绪信号与断连事件都无法处理），
 * 故只投递事件，由 BLUFI 事件任务执行。
 */
static void blufi_wifi_got_ip(void)
{
    blufi_evt_item_t *item;

    /* 收尾不依赖 BLE 链路：手机端常在配置下发后即断开，链路状态只决定
     * 成功上报能否发出，不应阻塞落盘、停配网与后续建连。
     *
     * 只有配网期间的联网成功才需要收尾：常规联网（上电自动联网、断线重连）
     * 取得 IP 时若同样投递收尾事件，事件在无消费者时积压，会被下一次配网
     * 启动时立即执行，使配网提前结束并把上一轮凭据写回存储。 */
    if (s_blufi_evt_q == NULL || s_blufi_start == 0) {
        return;
    }
    item = (blufi_evt_item_t *)malloc(sizeof(blufi_evt_item_t));
    if (item == NULL) {
        return;
    }
    memset(item, 0, sizeof(*item));
    item->evt = BLUFI_EVT_FINALIZE;
    if (xQueueSend(s_blufi_evt_q, &item, 0) != pdPASS) {
        free(item);
    }
}

