/**
 * @file      axk_hal_wifi.h
 * @brief     应用层 HAL —— WiFi 接口契约
 * @author    Master-Yang
 * @date      2026-08-20
 * @version   1.0.0
 *
 * 设计原则（薄封装）：
 * - 本接口只提供"能力 + 事件上报"，不包含产品逻辑
 *   （重连策略 / 语音播报 / RTC 通知 / OTA 触发由 app 层实现）。
 * - 连接状态的权威值由 app 层维护（单一事实源），本层不提供全局状态变量；
 *   查询接口仅供 app 启动时同步一次真实链路状态。
 * - 返回值约定：0 = 成功，负值 = 错误码。
 * - 事件回调运行在实现方的事件上下文中，回调内禁止阻塞。
 */

#ifndef AXK_HAL_WIFI_H
#define AXK_HAL_WIFI_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* SSID 与密码最大长度（含结尾 '\0'） */
#define AXK_HAL_WIFI_SSID_MAX_LEN 33
#define AXK_HAL_WIFI_PWD_MAX_LEN  65

/* WiFi 事件类型 */
typedef enum {
    AXK_HAL_WIFI_EVT_CONNECTING,   /* 正在连接 AP（关联中） */
    AXK_HAL_WIFI_EVT_CONNECTED,    /* 已连上 AP（尚未获得 IP） */
    AXK_HAL_WIFI_EVT_DISCONNECTED, /* 与 AP 断开 */
    AXK_HAL_WIFI_EVT_GOT_IP,       /* DHCP 完成，网络就绪 */
    AXK_HAL_WIFI_EVT_SCAN_DONE,    /* 扫描完成 */
} axk_hal_wifi_evt_t;

/* WiFi 断开原因（DISCONNECTED 事件有效；芯片无关语义） */
typedef enum {
    AXK_HAL_WIFI_DISC_NONE   = -1, /* 非断开事件或无原因 */
    AXK_HAL_WIFI_DISC_USER   = 0,  /* 用户主动断开/连接被取消 */
    AXK_HAL_WIFI_DISC_FAILED = 1,  /* 连接失败或被网络侧断开 */
} axk_hal_wifi_disc_reason_t;

/* 事件载荷 */
typedef struct {
    axk_hal_wifi_evt_t       evt;   /* 事件类型 */
    axk_hal_wifi_disc_reason_t reason; /* DISCONNECTED 时有效：断开原因 */
    int                      ap_count; /* SCAN_DONE 时有效：扫描到的 AP 数量 */
} axk_hal_wifi_evt_info_t;

/* 事件回调：由实现方在事件上下文中调用，回调内禁止阻塞 */
typedef void (*axk_hal_wifi_evt_cb_t)(const axk_hal_wifi_evt_info_t *info,
                                      void *arg);

/* 扫描结果中的 AP 信息 */
typedef struct {
    char    ssid[AXK_HAL_WIFI_SSID_MAX_LEN]; /* SSID */
    uint8_t bssid[6];                        /* BSSID */
    int8_t  rssi;                            /* 信号强度（dBm） */
    uint8_t channel;                         /* 信道 */
    uint8_t authmode;                        /* 0=open 1=wep 2=wpa 3=wpa2 4=other */
    bool    enterprise;                      /* 企业级网络（需账号认证，本设备不提供） */
} axk_hal_wifi_ap_t;

/**
 * @brief  初始化 WiFi 子系统并注册事件回调。
 * @param[in]  cb  事件回调（不可为 NULL）
 * @param[in]  arg 回调上下文参数
 * @return  0 成功；负值错误码
 */
int axk_hal_wifi_init(axk_hal_wifi_evt_cb_t cb, void *arg);

/**
 * @brief  反初始化 WiFi 子系统。
 * @return  0 成功；负值错误码
 */
int axk_hal_wifi_deinit(void);

/**
 * @brief  以 STA 模式连接指定 AP。
 * @param[in]  ssid  AP 名称（不可为 NULL）
 * @param[in]  pwd   密码（可为 NULL，表示开放网络）
 * @return  0 成功；负值错误码
 */
int axk_hal_wifi_sta_connect(const char *ssid, const char *pwd);

/**
 * @brief  断开当前 STA 连接。
 * @return  0 成功；负值错误码
 */
int axk_hal_wifi_sta_disconnect(void);

/**
 * @brief  启用/禁用自动重连。
 * @param[in]  enable  true 启用；false 禁用
 * @return  0 成功；负值错误码
 */
int axk_hal_wifi_sta_autoconnect(bool enable);

/**
 * @brief  查询当前链路是否已连接。
 * @note   仅供 app 启动时同步一次真实状态；产品决策请使用 app 维护的权威状态。
 * @return  true 已连接；false 未连接
 */
bool axk_hal_wifi_sta_is_connected(void);

/**
 * @brief  查询 Wi-Fi 链路状态机当前状态名（诊断用）。
 * @note   由 app 层连接管理实现，取值如 NO_CRED/CONNECTING/ONLINE/WAIT/GIVEUP。
 *         仅用于测试与 AT 诊断，不参与业务判断。
 * @return  状态名字符串；未初始化时返回 NO_CRED
 */
const char *axk_hal_wifi_link_state_name(void);

/**
 * @brief  查询本轮已发起的真实连接尝试次数（诊断用）。
 * @note   由 app 层状态机维护；连接成功后清零。
 * @return  尝试次数
 */
uint8_t axk_hal_wifi_link_attempt_count(void);

/**
 * @brief  获取 STA MAC 地址（用于设备标识 / URL 拼接）。
 * @param[out]  mac  6 字节 MAC（不可为 NULL）
 * @return  0 成功；负值错误码
 */
int axk_hal_wifi_get_mac(uint8_t mac[6]);

/**
 * @brief  获取当前 STA 信号强度（dBm）。
 * @param[out]  rssi  信号强度输出（不可为 NULL）
 * @return  0 成功；负值错误码
 */
int axk_hal_wifi_get_rssi(int *rssi);

/**
 * @brief  获取当前已关联的网络名（实时值，不是存储的配置值）。
 * @note   用于确认"此刻连的是哪个网络"：存储值只说明配置，不说明现状。
 *         配网据此判定接入是否真的落在目标网络上——设备回落到其它网络时
 *         不得判为配网成功。
 * @param[out]  ssid  输出缓冲（不可为 NULL）
 * @param[in]   len   缓冲大小（不应小于 AXK_HAL_WIFI_SSID_MAX_LEN）
 * @return  0 成功且已关联；负值表示未关联、不支持或参数错误
 */
int axk_hal_wifi_get_ssid(char *ssid, size_t len);

/**
 * @brief  获取 STA 当前 IPv4 地址（点分十进制字符串）。
 * @param[out]  ip_str  输出缓冲（不可为 NULL）
 * @param[in]   len     缓冲大小
 * @return  0 成功；负值错误码
 */
int axk_hal_wifi_get_ip(char *ip_str, size_t len);

/* ======================== 接入结果查询（供配网判定失败原因） ======================== */

/**
 * 最近一次接入尝试的归一化结果。
 * 目的：让上层不必只靠超时判断失败——协议栈在处理认证/关联时已拿到明确的
 * 状态码与原因码，本查询把它归一化为这三个取值，避免把协议细节泄漏到业务层。
 */
typedef enum {
    AXK_HAL_WIFI_CONN_UNKNOWN = 0, /**< 尚无结果、本次尝试仍在进行，或结果不属于所查询的网络 */
    AXK_HAL_WIFI_CONN_ACCEPTED,    /**< 认证/关联被接受 */
    AXK_HAL_WIFI_CONN_REJECTED,    /**< 对方给出明确的拒绝或失败码（最常见的原因是密码不正确） */
    AXK_HAL_WIFI_CONN_NO_RESPONSE, /**< 未获应答即结束（多为目标不在范围内或信号过弱） */
} axk_hal_wifi_conn_result_t;

/**
 * @brief  查询指定网络的最近一次接入结果。
 * @param[in]  ssid        目标网络名（不可为 NULL）：实现应确认结果属于该网络，
 *                         避免把上一次尝试的残留结果当作本次结果
 * @param[out] result      归一化结果（不可为 NULL）
 * @param[out] status_code 原始 802.11 状态码（可为 NULL，用于诊断）
 * @param[out] reason_code 原始 802.11 原因码（可为 NULL，用于诊断）
 * @return  0 查询成功；负值表示不支持或参数错误（调用方据此退回超时判定）
 */
int axk_hal_wifi_get_connect_result(const char *ssid,
                                    axk_hal_wifi_conn_result_t *result,
                                    int *status_code, int *reason_code);

/**
 * @brief  启动一次异步扫描，完成后上报 AXK_HAL_WIFI_EVT_SCAN_DONE。
 * @return  0 成功；负值错误码
 */
int axk_hal_wifi_scan_start(void);

/**
 * @brief  查询是否仍有扫描在进行。
 * @return  true 扫描未完成；false 空闲或已超时
 * @note   从 scan_start 成功起为 true，SCAN_DONE 后转 false；实现带超时兜底，
 *         避免驱动漏报事件时调用方永久等待。
 */
bool axk_hal_wifi_scan_is_busy(void);

/**
 * @brief  获取扫描结果（在 SCAN_DONE 事件后调用）。
 * @param[out]  aps       结果缓冲区（不可为 NULL）
 * @param[in]   max_count 缓冲区可容纳的 AP 数量
 * @return  实际返回的 AP 数量；负值错误码
 */
int axk_hal_wifi_scan_get_results(axk_hal_wifi_ap_t *aps, int max_count);

/* ======================== 临时热点（配网用） ======================== */

/**
 * @brief  查询本芯片是否提供临时热点能力。
 * @note   配网入口在产生提示音、断网、扫描等副作用之前先查本接口，
 *         据此选择网页配网还是 BLE 配网；避免"先做一半切换再发现不支持"。
 * @return true 提供热点能力；false 不提供。
 */
bool axk_hal_wifi_ap_supported(void);

/**
 * @brief 热点启动参数。
 * @note  热点 IP 与 DHCP 池由实现按平台惯例选取，不在契约中暴露，避免字节序误用；
 *        需要热点 IP 时用 axk_hal_wifi_ap_get_ip()。
 */
typedef struct {
    const char *ssid;       /**< 热点名称（不可为 NULL） */
    const char *pwd;        /**< 密码；NULL 或空串表示开放热点 */
    uint8_t     channel;    /**< 信道；0 表示由实现选择默认信道 */
    bool        use_dhcpd;  /**< 是否由本端提供 DHCP 服务 */
} axk_hal_wifi_ap_cfg_t;

/**
 * @brief  启动热点（含 DHCP 服务端，按 cfg 指定）。
 * @param[in]  cfg  启动参数（不可为 NULL）
 * @return  0 成功；负值错误码（不支持时返回 -1）
 */
int axk_hal_wifi_ap_start(const axk_hal_wifi_ap_cfg_t *cfg);

/**
 * @brief  停止热点。
 * @return  0 成功；负值错误码
 */
int axk_hal_wifi_ap_stop(void);

/**
 * @brief  查询热点当前 IPv4 地址（点分十进制字符串）。
 * @param[out]  ip_str  输出缓冲（不可为 NULL）
 * @param[in]   len     缓冲大小
 * @return  0 成功；负值错误码
 */
int axk_hal_wifi_ap_get_ip(char *ip_str, size_t len);

/**
 * @brief  当前是否有终端关联到本机热点。
 *
 * 配网热点用于判断"扫描会不会打扰正在使用页面的用户"：扫描期间射频离开工作信道，
 * 已关联的终端可能掉线，因此有终端关联时应避免扫描。
 *
 * @return  true 有终端关联；false 无终端关联，或该芯片未提供热点能力
 */
bool axk_hal_wifi_ap_has_sta(void);

#endif /* AXK_HAL_WIFI_H */
