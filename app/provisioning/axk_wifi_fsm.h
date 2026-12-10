/**
 * @file      axk_wifi_fsm.h
 * @brief     Wi-Fi 链路状态机（纯逻辑，不依赖 RTOS 与芯片 HAL）
 * @author    Master-Yang
 * @date      2026-11-27
 * @version   1.0.0
 *
 * 状态机只负责状态迁移、尝试计数与提示音时机；发起连接、播放提示音、
 * 通知 RTC 等动作由调用方通过 axk_wifi_fsm_ops_t 注入。时间由调用方以
 * 毫秒传入，便于主机单元测试。
 */

#ifndef AXK_WIFI_FSM_H
#define AXK_WIFI_FSM_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Wi-Fi 链路状态。
 */
typedef enum {
    AXK_WIFI_FSM_NO_CRED = 0,   /**< 没有可用凭据，不发起连接 */
    AXK_WIFI_FSM_CONNECTING,    /**< 上电或配网收尾后的首次连接 */
    AXK_WIFI_FSM_ONLINE,        /**< 已拿到 IP */
    AXK_WIFI_FSM_LOST,          /**< 刚检测到断链，确认中 */
    AXK_WIFI_FSM_WAIT,          /**< 退避等待，可播 7 号提示音 */
    AXK_WIFI_FSM_ATTEMPT,       /**< 一次连接尝试进行中 */
    AXK_WIFI_FSM_GIVEUP,        /**< 尝试次数用尽，停止重连 */
    AXK_WIFI_FSM_PROV,          /**< 配网占用射频 */
    AXK_WIFI_FSM_STOPPED        /**< 用户主动停止或忘记网络 */
} axk_wifi_fsm_state_t;

/**
 * @brief 状态机事件。
 */
typedef enum {
    AXK_WIFI_FSM_EVT_START = 0,       /**< 上电/配网收尾：开始首次连接 */
    AXK_WIFI_FSM_EVT_LINK_DOWN,       /**< 链路断开（AP 消失或尝试失败） */
    AXK_WIFI_FSM_EVT_GOT_IP,          /**< 拿到 IP */
    AXK_WIFI_FSM_EVT_USER_DISCONNECT, /**< 用户主动断开 */
    AXK_WIFI_FSM_EVT_PROV_ENTER,      /**< 进入配网 */
    AXK_WIFI_FSM_EVT_PROV_EXIT,       /**< 配网收尾 */
    AXK_WIFI_FSM_EVT_STOP,            /**< 停止重连（无凭据/发起失败） */
    AXK_WIFI_FSM_EVT_RESET            /**< 清零计数，状态不变 */
} axk_wifi_fsm_event_t;

/**
 * @brief 对外状态文本。
 */
typedef enum {
    AXK_WIFI_FSM_STATUS_NONE = 0,
    AXK_WIFI_FSM_STATUS_CONNECTING,
    AXK_WIFI_FSM_STATUS_ONLINE,
    AXK_WIFI_FSM_STATUS_LOST,
    AXK_WIFI_FSM_STATUS_GIVEUP
} axk_wifi_fsm_status_t;

/**
 * @brief 状态机动作回调。
 */
typedef struct {
    void (*connect)(void *ctx);              /**< 发起一次连接 */
    void (*prompt)(void *ctx, uint8_t index); /**< 请求播放系统提示音 */
    void (*rtc_lost)(void *ctx);             /**< 通知 RTC 层链路断开 */
    void (*rtc_ready)(void *ctx);            /**< 通知 RTC 层链路可用 */
    void (*status)(void *ctx, axk_wifi_fsm_status_t status); /**< 发布状态 */
    bool (*audio_busy)(void *ctx);           /**< 系统提示音是否在播/待播 */
} axk_wifi_fsm_ops_t;

/**
 * @brief 状态机实例。
 */
typedef struct {
    const axk_wifi_fsm_ops_t *ops;
    void *ctx;
    axk_wifi_fsm_state_t state;
    uint8_t  attempt;              /**< 已发起的真实连接尝试次数 */
    bool     credentials_valid;    /**< 是否有可用凭据 */
    bool     link_up;              /**< 当前是否已拿到 IP */
    bool     giveup_prompted;      /**< 21 号是否已播 */
    bool     prompt7_waiting;      /**< 已请求 7 号，等待播放结束 */
    uint32_t last_7_ms;            /**< 上次请求 7 号的时刻 */
    uint32_t state_deadline_ms;    /**< 当前状态的下一个时间点 */
    uint32_t attempt_start_ms;     /**< 本次尝试的起始时刻 */
    uint32_t wait_ms;              /**< 下一次退避时长 */
    uint32_t prompt_guard_ms;      /**< 等提示音结束的上限 */
} axk_wifi_fsm_t;

void axk_wifi_fsm_init(axk_wifi_fsm_t *fsm, const axk_wifi_fsm_ops_t *ops, void *ctx);
void axk_wifi_fsm_set_credentials(axk_wifi_fsm_t *fsm, bool valid);
void axk_wifi_fsm_set_link_up(axk_wifi_fsm_t *fsm, bool up);
void axk_wifi_fsm_reset(axk_wifi_fsm_t *fsm, uint32_t now_ms);
void axk_wifi_fsm_event(axk_wifi_fsm_t *fsm, axk_wifi_fsm_event_t evt, uint32_t now_ms);
void axk_wifi_fsm_tick(axk_wifi_fsm_t *fsm, uint32_t now_ms);
axk_wifi_fsm_state_t axk_wifi_fsm_state(const axk_wifi_fsm_t *fsm);
uint8_t axk_wifi_fsm_attempt(const axk_wifi_fsm_t *fsm);

#ifdef __cplusplus
}
#endif

#endif /* AXK_WIFI_FSM_H */
