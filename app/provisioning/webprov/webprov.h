/**
 * @file      webprov.h
 * @brief     网页配网（SoftAP + 内置页面）对外接口。
 * @author    Master-Yang
 * @date      2026-09-21
 * @version   1.0.0
 *
 * 独立入口的配网方式：启动热点与内置网页，用户在页面选择网络并输入密码；
 * 设备连接成功后保存凭据并退出配网。与现有 BLE（BLUFI）配网互不干扰。
 */

#ifndef AXK_WEBPROV_H
#define AXK_WEBPROV_H

#include <stdbool.h>

/** 配网阶段 */
typedef enum {
    AXK_WEBPROV_IDLE = 0,     /**< 未运行 */
    AXK_WEBPROV_AP_UP,        /**< 热点已起，等待页面提交 */
    AXK_WEBPROV_CONNECTING,   /**< 已收到凭据，正在连接 */
    AXK_WEBPROV_SUCCESS,      /**< 已连接并保存凭据（热点将在数秒后停止） */
    AXK_WEBPROV_FAIL,         /**< 连接失败，可重试 */
} axk_webprov_state_t;

/**
 * 失败原因分档（页面据此提示）。
 * 分档取自设备侧可判定的证据，逐档给出可执行的下一步：
 * - 目标网络是否出现在扫描结果中；
 * - 是否曾关联成功（关联成功说明密码已被接受，问题出在取地址环节）；
 * - 协议栈给出的接入结果（被拒绝／无应答），用于把失败尽快反馈给用户，
 *   而不是只能等满超时。
 */
typedef enum {
    AXK_WEBPROV_FAIL_NONE = 0,
    AXK_WEBPROV_FAIL_AP_NOT_FOUND,  /**< 目标网络不在扫描结果中 */
    AXK_WEBPROV_FAIL_REJECTED,      /**< 对方明确拒绝本次接入：多为密码不正确 */
    AXK_WEBPROV_FAIL_NO_RESPONSE,   /**< 未获应答：多为不在范围或信号过弱 */
    AXK_WEBPROV_FAIL_DHCP,          /**< 已关联成功但未取得地址（网络侧问题） */
} axk_webprov_fail_t;

/** 启动失败原因（返回码取负值，与 HAL 的 0/负值约定一致） */
typedef enum {
    AXK_WEBPROV_ERR_UNSUPPORTED = -1,    /**< 该芯片未提供热点能力 */
    AXK_WEBPROV_ERR_AP_START = -2,       /**< 热点启动失败 */
    AXK_WEBPROV_ERR_RESOURCE = -3,       /**< 资源不足（缓冲或任务申请失败） */
    AXK_WEBPROV_ERR_SESSION_ACTIVE = -4, /**< 对话进行中，先结束后再进入配网 */
    AXK_WEBPROV_ERR_ALREADY_ACTIVE = -5, /**< 已在配网中：本次未发起切换（幂等返回） */
} axk_webprov_err_t;

/**
 * @brief  启动网页配网（热点 + 页面服务）；已运行时不重复启动。
 * @return  0 成功（本次真正发起切换）；AXK_WEBPROV_ERR_ALREADY_ACTIVE 表示已在配网中、
 *          本次未做任何切换；其余为 axk_webprov_err_t 中的负值错误码。
 * @note   调用方据此区分"本次进入"与"重复进入"：同一句配网指令会经离线与云端两条
 *         识别路径先后到达，只有真正发起切换的那一次才应播提示音。
 */
int axk_webprov_start(void);

/**
 * @brief  停止网页配网并释放资源。
 * @return  0 成功；负值错误码
 */
int axk_webprov_stop(void);

/**
 * @brief  是否处于配网过程中（含连接中与失败可重试）。
 */
bool axk_webprov_is_active(void);

/**
 * @brief  是否处于“配网成功、热点保留等待期间”。
 *
 * @note   此阶段热点可能仍在服务（页面展示结果），但联网与云端建联已经
 *         恢复，不应再按“配网占用射频”把连接管理挡回去。
 */
bool axk_webprov_success_hold(void);

/**
 * @brief  当前阶段。
 */
axk_webprov_state_t axk_webprov_get_state(void);

/**
 * @brief  最近一次失败原因（无失败时为 AXK_WEBPROV_FAIL_NONE）。
 */
axk_webprov_fail_t axk_webprov_get_fail(void);

/**
 * @brief  已提交的目标网络名（未提交时为空串）。
 */
const char *axk_webprov_get_target_ssid(void);

/**
 * @brief  本次配网的热点名（未启动时为空串）。
 */
const char *axk_webprov_get_ap_ssid(void);

/**
 * @brief  服务任务当前所处阶段（诊断用）。
 * @note   任务被某次等待卡住时，对外只表现为"热点一直在、页面不响应"；
 *         该字段把"卡住"变成"卡在哪一步"（取值形如 wait/dns/http-accept/
 *         http-read/http-send/submit/tick）。除定位外不依赖它。
 */
const char *axk_webprov_get_phase(void);

#endif /* AXK_WEBPROV_H */
