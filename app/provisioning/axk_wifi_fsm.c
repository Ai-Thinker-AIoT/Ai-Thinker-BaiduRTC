/**
 * @file      axk_wifi_fsm.c
 * @brief     Wi-Fi 链路状态机实现（纯逻辑，不依赖 RTOS 与芯片 HAL）
 * @author    Master-Yang
 * @date      2026-11-27
 * @version   1.0.0
 *
 * 关键规则：
 *   1. 只有“已联网 -> 断链”才进入断网流程；断网期间的失败是尝试失败。
 *   2. 每次进入“尝试中”计数加一，10 是 10 次真实尝试。
 *   3. 7 号在两次尝试之间播，间隔不小于 30 秒；播完再发起尝试。
 *   4. 第 10 次尝试失败后播一次 21，随后停止重连。
 */

#include <string.h>

#include "axk_config.h"
#include "axk_wifi_fsm.h"

/**
 * @brief 播放系统提示音。
 */
static void fsm_prompt(axk_wifi_fsm_t *fsm, uint8_t index)
{
    if (fsm->ops != NULL && fsm->ops->prompt != NULL) {
        fsm->ops->prompt(fsm->ctx, index);
    }
}

/**
 * @brief 发布状态。
 */
static void fsm_status(axk_wifi_fsm_t *fsm, axk_wifi_fsm_status_t status)
{
    if (fsm->ops != NULL && fsm->ops->status != NULL) {
        fsm->ops->status(fsm->ctx, status);
    }
}

/**
 * @brief 通知 RTC 层链路断开。
 */
static void fsm_rtc_lost(axk_wifi_fsm_t *fsm)
{
    if (fsm->ops != NULL && fsm->ops->rtc_lost != NULL) {
        fsm->ops->rtc_lost(fsm->ctx);
    }
}

/**
 * @brief 通知 RTC 层链路可用。
 */
static void fsm_rtc_ready(axk_wifi_fsm_t *fsm)
{
    if (fsm->ops != NULL && fsm->ops->rtc_ready != NULL) {
        fsm->ops->rtc_ready(fsm->ctx);
    }
}

/**
 * @brief 发起一次连接尝试。
 */
static void fsm_connect(axk_wifi_fsm_t *fsm)
{
    if (fsm->ops != NULL && fsm->ops->connect != NULL) {
        fsm->ops->connect(fsm->ctx);
    }
}

/**
 * @brief 系统提示音是否仍在播放或有待播请求。
 */
static bool fsm_audio_busy(axk_wifi_fsm_t *fsm)
{
    if (fsm->ops != NULL && fsm->ops->audio_busy != NULL) {
        return fsm->ops->audio_busy(fsm->ctx);
    }
    return false;
}

/**
 * @brief 进入结束状态：只播一次 21 号。
 */
static void fsm_giveup(axk_wifi_fsm_t *fsm)
{
    fsm->state = AXK_WIFI_FSM_GIVEUP;
    fsm->prompt7_waiting = false;
    if (!fsm->giveup_prompted) {
        fsm->giveup_prompted = true;
        fsm_prompt(fsm, 21);
    }
    fsm_status(fsm, AXK_WIFI_FSM_STATUS_GIVEUP);
}

/**
 * @brief 开始一次真实连接尝试；次数用尽则结束。
 */
static void fsm_start_attempt(axk_wifi_fsm_t *fsm, uint32_t now_ms)
{
    if (fsm->attempt >= AXK_WIFI_MAX_RETRY_COUNT) {
        fsm_giveup(fsm);
        return;
    }
    fsm->attempt++;
    fsm->state = AXK_WIFI_FSM_ATTEMPT;
    fsm->attempt_start_ms = now_ms;
    fsm->state_deadline_ms = now_ms + AXK_WIFI_ATTEMPT_TIMEOUT_MS;
    fsm_connect(fsm);
}

/**
 * @brief 本次尝试失败：按退避进入等待，或用尽次数后结束。
 */
static void fsm_attempt_failed(axk_wifi_fsm_t *fsm, uint32_t now_ms)
{
    if (fsm->attempt >= AXK_WIFI_MAX_RETRY_COUNT) {
        fsm_giveup(fsm);
        return;
    }
    fsm->state = AXK_WIFI_FSM_WAIT;
    fsm->prompt7_waiting = false;
    fsm->state_deadline_ms = now_ms + fsm->wait_ms;
    if (fsm->wait_ms < AXK_WIFI_RETRY_MAX_MS) {
        fsm->wait_ms *= 2;
        if (fsm->wait_ms > AXK_WIFI_RETRY_MAX_MS) {
            fsm->wait_ms = AXK_WIFI_RETRY_MAX_MS;
        }
    }
}

/**
 * @brief 进入首次连接（上电或配网收尾）。
 */
static void fsm_start_connecting(axk_wifi_fsm_t *fsm, uint32_t now_ms)
{
    fsm->state = AXK_WIFI_FSM_CONNECTING;
    fsm->link_up = false;
    fsm->attempt = 0;
    fsm->giveup_prompted = false;
    fsm->prompt7_waiting = false;
    fsm->last_7_ms = 0;
    fsm->wait_ms = AXK_WIFI_RETRY_MIN_MS;
    fsm->state_deadline_ms = now_ms;
    fsm_status(fsm, AXK_WIFI_FSM_STATUS_CONNECTING);
    fsm_prompt(fsm, 3);
}

/**
 * @brief 已联网。
 */
static void fsm_online(axk_wifi_fsm_t *fsm)
{
    fsm->state = AXK_WIFI_FSM_ONLINE;
    fsm->link_up = true;
    fsm->attempt = 0;
    fsm->giveup_prompted = false;
    fsm->prompt7_waiting = false;
    fsm->last_7_ms = 0;
    fsm->wait_ms = AXK_WIFI_RETRY_MIN_MS;
    fsm_rtc_ready(fsm);
    fsm_status(fsm, AXK_WIFI_FSM_STATUS_ONLINE);
}

/**
 * @brief 刚检测到断链，先确认 1 秒。
 */
static void fsm_enter_lost(axk_wifi_fsm_t *fsm, uint32_t now_ms)
{
    fsm->state = AXK_WIFI_FSM_LOST;
    fsm->link_up = false;
    fsm->state_deadline_ms = now_ms + AXK_WIFI_LOST_DEBOUNCE_MS;
    fsm->wait_ms = AXK_WIFI_RETRY_MIN_MS;
    fsm->prompt7_waiting = false;
    fsm_rtc_lost(fsm);
    fsm_status(fsm, AXK_WIFI_FSM_STATUS_LOST);
}

/**
 * @brief 断链确认完成，进入等待；首次等待立即到期，由 7 号提示音控制起播。
 */
static void fsm_enter_wait(axk_wifi_fsm_t *fsm, uint32_t now_ms)
{
    fsm->state = AXK_WIFI_FSM_WAIT;
    fsm->state_deadline_ms = now_ms;
    fsm->prompt7_waiting = false;
}

void axk_wifi_fsm_init(axk_wifi_fsm_t *fsm, const axk_wifi_fsm_ops_t *ops, void *ctx)
{
    if (fsm == NULL) {
        return;
    }
    memset(fsm, 0, sizeof(*fsm));
    fsm->ops = ops;
    fsm->ctx = ctx;
    fsm->state = AXK_WIFI_FSM_NO_CRED;
    fsm->wait_ms = AXK_WIFI_RETRY_MIN_MS;
}

void axk_wifi_fsm_set_credentials(axk_wifi_fsm_t *fsm, bool valid)
{
    if (fsm != NULL) {
        fsm->credentials_valid = valid;
    }
}

void axk_wifi_fsm_set_link_up(axk_wifi_fsm_t *fsm, bool up)
{
    if (fsm != NULL) {
        fsm->link_up = up;
    }
}

void axk_wifi_fsm_reset(axk_wifi_fsm_t *fsm, uint32_t now_ms)
{
    (void)now_ms;
    if (fsm == NULL) {
        return;
    }
    fsm->attempt = 0;
    fsm->wait_ms = AXK_WIFI_RETRY_MIN_MS;
    fsm->giveup_prompted = false;
    fsm->prompt7_waiting = false;
    fsm->last_7_ms = 0;
}

void axk_wifi_fsm_event(axk_wifi_fsm_t *fsm, axk_wifi_fsm_event_t evt, uint32_t now_ms)
{
    bool was_online;

    if (fsm == NULL) {
        return;
    }

    switch (evt) {
    case AXK_WIFI_FSM_EVT_START:
        if (fsm->credentials_valid) {
            fsm_start_connecting(fsm, now_ms);
        } else {
            fsm->state = AXK_WIFI_FSM_NO_CRED;
            fsm->link_up = false;
        }
        break;

    case AXK_WIFI_FSM_EVT_LINK_DOWN:
        fsm->link_up = false;
        if (fsm->state == AXK_WIFI_FSM_ONLINE) {
            fsm_enter_lost(fsm, now_ms);
        } else if (fsm->state == AXK_WIFI_FSM_ATTEMPT) {
            /* 只接受本次尝试开始之后的事件；旧事件不重复计数 */
            if ((int32_t)(now_ms - fsm->attempt_start_ms) >= 0) {
                fsm_attempt_failed(fsm, now_ms);
            }
        }
        break;

    case AXK_WIFI_FSM_EVT_GOT_IP:
        fsm->link_up = true;
        if (fsm->state != AXK_WIFI_FSM_PROV &&
            (fsm->state == AXK_WIFI_FSM_ATTEMPT ||
             fsm->state == AXK_WIFI_FSM_CONNECTING ||
             fsm->state == AXK_WIFI_FSM_LOST ||
             fsm->state == AXK_WIFI_FSM_WAIT)) {
            fsm_online(fsm);
        }
        break;

    case AXK_WIFI_FSM_EVT_USER_DISCONNECT:
        if (fsm->state != AXK_WIFI_FSM_PROV) {
            was_online = (fsm->state == AXK_WIFI_FSM_ONLINE ||
                          fsm->state == AXK_WIFI_FSM_ATTEMPT ||
                          fsm->state == AXK_WIFI_FSM_WAIT ||
                          fsm->state == AXK_WIFI_FSM_LOST);
            if (was_online) {
                fsm_rtc_lost(fsm);
            }
            fsm->state = AXK_WIFI_FSM_STOPPED;
            fsm->link_up = false;
            fsm->prompt7_waiting = false;
        }
        break;

    case AXK_WIFI_FSM_EVT_PROV_ENTER:
        was_online = (fsm->state == AXK_WIFI_FSM_ONLINE ||
                      fsm->state == AXK_WIFI_FSM_ATTEMPT ||
                      fsm->state == AXK_WIFI_FSM_WAIT ||
                      fsm->state == AXK_WIFI_FSM_LOST);
        if (was_online) {
            fsm_rtc_lost(fsm);
        }
        fsm->state = AXK_WIFI_FSM_PROV;
        fsm->link_up = false;
        fsm->attempt = 0;
        fsm->wait_ms = AXK_WIFI_RETRY_MIN_MS;
        fsm->giveup_prompted = false;
        fsm->prompt7_waiting = false;
        fsm->last_7_ms = 0;
        break;

    case AXK_WIFI_FSM_EVT_PROV_EXIT:
        if (fsm->link_up) {
            fsm_online(fsm);
        } else if (fsm->credentials_valid) {
            fsm_start_connecting(fsm, now_ms);
        } else {
            fsm->state = AXK_WIFI_FSM_NO_CRED;
        }
        break;

    case AXK_WIFI_FSM_EVT_STOP:
        fsm->state = AXK_WIFI_FSM_STOPPED;
        fsm->link_up = false;
        fsm->prompt7_waiting = false;
        break;

    case AXK_WIFI_FSM_EVT_RESET:
        fsm->attempt = 0;
        fsm->wait_ms = AXK_WIFI_RETRY_MIN_MS;
        fsm->giveup_prompted = false;
        fsm->prompt7_waiting = false;
        fsm->last_7_ms = 0;
        break;

    default:
        break;
    }
}

void axk_wifi_fsm_tick(axk_wifi_fsm_t *fsm, uint32_t now_ms)
{
    if (fsm == NULL) {
        return;
    }

    switch (fsm->state) {
    case AXK_WIFI_FSM_CONNECTING:
        fsm_start_attempt(fsm, now_ms);
        break;

    case AXK_WIFI_FSM_LOST:
        if ((int32_t)(now_ms - fsm->state_deadline_ms) >= 0) {
            fsm_enter_wait(fsm, now_ms);
        }
        break;

    case AXK_WIFI_FSM_WAIT:
        if (fsm->prompt7_waiting) {
            if ((int32_t)(now_ms - fsm->prompt_guard_ms) < 0 && fsm_audio_busy(fsm)) {
                return;
            }
            fsm->prompt7_waiting = false;
        }
        if (fsm->last_7_ms == 0 ||
            (uint32_t)(now_ms - fsm->last_7_ms) >= AXK_WIFI_PROMPT_7_REPEAT_MS) {
            fsm_prompt(fsm, 7);
            fsm->last_7_ms = now_ms;
            fsm->prompt7_waiting = true;
            fsm->prompt_guard_ms = now_ms + AXK_WIFI_PROMPT_GUARD_MS;
            return;
        }
        if ((int32_t)(now_ms - fsm->state_deadline_ms) < 0) {
            return;
        }
        fsm_start_attempt(fsm, now_ms);
        break;

    case AXK_WIFI_FSM_ATTEMPT:
        if ((int32_t)(now_ms - fsm->state_deadline_ms) >= 0) {
            fsm_attempt_failed(fsm, now_ms);
        }
        break;

    default:
        break;
    }
}

axk_wifi_fsm_state_t axk_wifi_fsm_state(const axk_wifi_fsm_t *fsm)
{
    return (fsm != NULL) ? fsm->state : AXK_WIFI_FSM_NO_CRED;
}

uint8_t axk_wifi_fsm_attempt(const axk_wifi_fsm_t *fsm)
{
    return (fsm != NULL) ? fsm->attempt : 0;
}
