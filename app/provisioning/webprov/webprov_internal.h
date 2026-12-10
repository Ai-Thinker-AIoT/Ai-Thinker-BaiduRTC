/**
 * @file      webprov_internal.h
 * @brief     网页配网内部接口（状态机与 HTTP 服务之间）。
 * @author    Master-Yang
 * @date      2026-09-21
 * @version   1.0.0
 *
 * 本头文件仅供 webprov.c 与 webprov_http.c 使用，不对外暴露。
 * 分工：webprov.c 持有会话状态与状态机；webprov_http.c 只做协议应答，
 * 需要改变会话状态时经下方内部接口回调，避免两处各写一份状态判断。
 */

#ifndef AXK_WEBPROV_INTERNAL_H
#define AXK_WEBPROV_INTERNAL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "axk_config.h"
#include "axk_hal_wifi.h"
#include "webprov.h"

/** 会话状态：状态机写入，HTTP 服务只读。 */
typedef struct {
    axk_webprov_state_t state;
    axk_webprov_fail_t  fail;
    char     ap_ssid[AXK_HAL_WIFI_SSID_MAX_LEN];     /* 本机热点名（由 MAC 派生） */
    char     target_ssid[AXK_HAL_WIFI_SSID_MAX_LEN]; /* 用户提交的目标网络名 */
    char     target_pwd[AXK_HAL_WIFI_PWD_MAX_LEN];
    bool     target_seen_in_scan;    /* 目标网络是否在提交时的扫描结果中 */
    bool     target_associated;      /* 本次尝试是否曾关联成功（用于区分取地址失败） */
    int      last_status_code;       /* 协议栈给出的原始 802.11 状态码（诊断用，-1 未知） */
    int      last_reason_code;       /* 协议栈给出的原始 802.11 原因码（诊断用，-1 未知） */
    char     token[AXK_WEBPROV_TOKEN_HEX + 1];
    char     ap_ip[16];
    uint32_t t_submit_ms;
    uint32_t t_state_ms;
} axk_webprov_ctx_t;

/**
 * 收发缓冲与扫描缓存。
 * 随会话建立时分配、会话结束时释放：不提供该能力的芯片不会为它占用内存。
 */
typedef struct {
    char              req[AXK_WEBPROV_REQ_MAX];
    char              path[AXK_WEBPROV_PATH_MAX];
    char              body[AXK_WEBPROV_RESP_MAX];
    char              hdr[256];
    char              extra[64];   /* 附加响应头；须独立于 hdr，避免自读自写 */
    axk_hal_wifi_ap_t aps[AXK_WEBPROV_AP_CACHE_MAX];
    int               aps_count;   /* aps 中已拷贝的有效条数（扫描进行中沿用） */
} axk_webprov_bufs_t;

extern axk_webprov_ctx_t   g_axk_webprov;
extern axk_webprov_bufs_t *g_axk_webprov_bufs;   /* 会话存活期间非空 */

/** 状态快照（供 HTTP 层渲染 /status）。 */
typedef struct {
    axk_webprov_state_t state;
    axk_webprov_fail_t  fail;
    const char         *target_ssid;
    uint32_t            elapsed_s;
    uint32_t            left_s;     /* 配网窗口剩余秒数（等待提交与失败可重试阶段有效） */
} axk_webprov_status_t;

/** 提交结果码：HTTP 层据此选择提示文案。 */
typedef enum {
    AXK_WEBPROV_SUBMIT_OK = 0,
    AXK_WEBPROV_SUBMIT_BUSY = -1,          /* 正在处理上一次提交 */
    AXK_WEBPROV_SUBMIT_STALE = -2,         /* 会话口令不匹配 */
    AXK_WEBPROV_SUBMIT_SELF_AP = -3,       /* 目标为设备自身热点 */
    AXK_WEBPROV_SUBMIT_CONNECT_FAIL = -4,  /* 连接请求未能发出 */
    AXK_WEBPROV_SUBMIT_ENDED = -5,         /* 配网已结束（超时退出或已停止） */
    AXK_WEBPROV_SUBMIT_BAD_PWD = -6,       /* 口令长度不符合目标网络的加密要求 */
    AXK_WEBPROV_SUBMIT_NOT_SAVED = -7,     /* 请求用已存凭据，但目标不是当前保存的网络 */
    AXK_WEBPROV_SUBMIT_SCANNING = -8,      /* 强制扫描进行中，暂不能发起连接 */
} axk_webprov_submit_t;

/** 忘记网络结果码：HTTP 层据此选择提示文案。 */
typedef enum {
    AXK_WEBPROV_FORGET_OK = 0,
    AXK_WEBPROV_FORGET_BUSY = -1,          /* 连接中或成功保持期，不能删除 */
    AXK_WEBPROV_FORGET_STALE = -2,         /* 会话口令不匹配 */
    AXK_WEBPROV_FORGET_ENDED = -3,         /* 配网已结束 */
    AXK_WEBPROV_FORGET_FAIL = -4,          /* 删除凭据失败 */
    AXK_WEBPROV_FORGET_SCANNING = -5,      /* 强制扫描进行中，暂不能删除 */
} axk_webprov_forget_t;

/** 结束配网结果码：HTTP 层据此选择提示文案。 */
typedef enum {
    AXK_WEBPROV_DONE_OK = 0,
    AXK_WEBPROV_DONE_STALE = -1,           /* 会话口令不匹配 */
    AXK_WEBPROV_DONE_NOT_READY = -2,       /* 尚未配网成功 */
    AXK_WEBPROV_DONE_ENDED = -3,           /* 配网已结束 */
} axk_webprov_done_t;

/* 协议应答与状态接口；均只在服务任务的上下文内调用。 */
void                 axk_webprov_dns_handle(int sock);      /* webprov_http.c */
void                 axk_webprov_http_handle(int listen_fd);/* webprov_http.c */
axk_webprov_submit_t axk_webprov_submit(const char *ssid, const char *pwd,
                                        const char *token, bool use_saved); /* webprov.c */
axk_webprov_forget_t axk_webprov_forget(const char *token); /* webprov.c */
axk_webprov_done_t   axk_webprov_done(const char *token);   /* webprov.c */
void                 axk_webprov_snapshot(axk_webprov_status_t *out); /* webprov.c */

/**
 * @brief  读取当前保存的 WiFi 名称（用于 /scan 标记“已保存网络”）。
 * @param[out]  ssid  输出缓冲
 * @param[in]   len   缓冲大小
 * @return  true 表示存在已保存网络；false 表示没有或读取失败
 * @note    只返回 SSID，不返回密码；密码只在 submit(use_saved) 内读取。
 */
bool                 axk_webprov_get_saved_ssid(char *ssid, size_t len); /* webprov.c */

/**
 * @brief  登记一次页面发起的强制扫描。
 * @return  true 表示请求已登记或已有扫描在进行；false 表示当前阶段不允许扫描
 * @note    只在等待提交/失败可重试阶段受理，且目标网络未处于已连接状态。
 *          实际扫描由状态机在下一拍启动，HTTP 应答路径不直接占用射频。
 */
bool                 axk_webprov_scan_force(void);         /* webprov.c */

/**
 * @brief  当前是否有强制扫描在排队、进行或刚完成（HAL 忙标志未清）。
 * @note   供 /scan 应答与提交入口判定；扫描完成顺序由 HAL 保证缓存先就绪。
 */
bool                 axk_webprov_scan_busy(void);          /* webprov.c */

/**
 * @brief  最近一次强制扫描是否启动失败（供 /scan 应答给页面提示）。
 */
bool                 axk_webprov_scan_failed(void);        /* webprov.c */

/**
 * @brief  上报"页面有交互"，用于续期配网窗口（webprov_http.c 调用）。
 * @note   仅页面自身的接口算交互；系统探测（强制门户探测等）不续期，
 *         避免终端挂着不动时热点长期开启。
 */
void                 axk_webprov_note_activity(void);       /* webprov.c */

/**
 * @brief  给套接字设收发上限（毫秒级），任何一次无上限的等待都要避免。
 * @note   服务任务同时承担状态机推进与页面服务，一次卡住就同时失去页面响应、
 *         静置收尾（热点不再自动关闭）与启停响应。协议栈里 `accept` 的等待上限
 *         取自 SO_RCVTIMEO，未设置时等价于"一直等"（lwIP `netconn_accept`）。
 */
void                 webprov_sock_bound(int fd);            /* webprov.c */

/**
 * @brief  服务任务当前所处阶段（诊断用，`webprov status` 里回报）。
 * @note   任务被某次等待卡住时，现象只是"热点一直在、页面不响应"，
 *         该变量把"卡住"变成"卡在哪一步"。
 */
extern const char *volatile g_webprov_phase;

#endif /* AXK_WEBPROV_INTERNAL_H */
