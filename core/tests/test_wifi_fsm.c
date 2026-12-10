/**
 * @file      test_wifi_fsm.c
 * @brief     Wi-Fi 链路状态机主机单元测试
 * @author    Master-Yang
 * @date      2026-11-27
 * @version   1.0.0
 *
 * 只测纯状态机：动作通过 mock 计数，时间由用例直接推进。
 */

#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "axk_config.h"
#include "axk_wifi_fsm.h"

typedef struct {
    int connect_count;
    int prompt3_count;
    int prompt7_count;
    int prompt21_count;
    int rtc_lost_count;
    int rtc_ready_count;
    int status_online_count;
    int status_lost_count;
    int status_giveup_count;
    bool audio_busy;
} mock_t;

static void mock_connect(void *ctx)
{
    ((mock_t *)ctx)->connect_count++;
}

static void mock_prompt(void *ctx, uint8_t index)
{
    mock_t *m = (mock_t *)ctx;

    if (index == 3) {
        m->prompt3_count++;
    } else if (index == 7) {
        m->prompt7_count++;
    } else if (index == 21) {
        m->prompt21_count++;
    }
}

static void mock_rtc_lost(void *ctx)
{
    ((mock_t *)ctx)->rtc_lost_count++;
}

static void mock_rtc_ready(void *ctx)
{
    ((mock_t *)ctx)->rtc_ready_count++;
}

static void mock_status(void *ctx, axk_wifi_fsm_status_t status)
{
    mock_t *m = (mock_t *)ctx;

    if (status == AXK_WIFI_FSM_STATUS_ONLINE) {
        m->status_online_count++;
    } else if (status == AXK_WIFI_FSM_STATUS_LOST) {
        m->status_lost_count++;
    } else if (status == AXK_WIFI_FSM_STATUS_GIVEUP) {
        m->status_giveup_count++;
    }
}

static bool mock_audio_busy(void *ctx)
{
    return ((mock_t *)ctx)->audio_busy;
}

static const axk_wifi_fsm_ops_t s_ops = {
    .connect = mock_connect,
    .prompt = mock_prompt,
    .rtc_lost = mock_rtc_lost,
    .rtc_ready = mock_rtc_ready,
    .status = mock_status,
    .audio_busy = mock_audio_busy,
};

static void fsm_setup(axk_wifi_fsm_t *fsm, mock_t *m, bool creds)
{
    memset(m, 0, sizeof(*m));
    axk_wifi_fsm_init(fsm, &s_ops, m);
    axk_wifi_fsm_set_credentials(fsm, creds);
}

/* 上电 -> 首次连接 -> GOT_IP */
static void test_start_online(void)
{
    axk_wifi_fsm_t fsm;
    mock_t m;

    fsm_setup(&fsm, &m, true);
    axk_wifi_fsm_event(&fsm, AXK_WIFI_FSM_EVT_START, 100);
    assert(fsm.state == AXK_WIFI_FSM_CONNECTING);
    assert(m.prompt3_count == 1);

    axk_wifi_fsm_tick(&fsm, 100);
    assert(fsm.state == AXK_WIFI_FSM_ATTEMPT);
    assert(fsm.attempt == 1);
    assert(m.connect_count == 1);

    axk_wifi_fsm_event(&fsm, AXK_WIFI_FSM_EVT_GOT_IP, 200);
    assert(fsm.state == AXK_WIFI_FSM_ONLINE);
    assert(fsm.attempt == 0);
    assert(m.rtc_ready_count == 1);
    assert(m.status_online_count == 1);

    printf("  PASS: 上电首次连接并 GOT_IP 进入 ONLINE\n");
}

/* 无凭据：不发起连接 */
static void test_no_credentials(void)
{
    axk_wifi_fsm_t fsm;
    mock_t m;

    fsm_setup(&fsm, &m, false);
    axk_wifi_fsm_event(&fsm, AXK_WIFI_FSM_EVT_START, 100);
    assert(fsm.state == AXK_WIFI_FSM_NO_CRED);

    axk_wifi_fsm_tick(&fsm, 200);
    assert(fsm.state == AXK_WIFI_FSM_NO_CRED);
    assert(m.connect_count == 0);

    printf("  PASS: 无凭据进入 NO_CRED 且不连接\n");
}

/* 在线断链：确认 1 秒 -> 播 7 -> 发起第 1 次重连 */
static void test_outage_prompt_and_attempt(void)
{
    axk_wifi_fsm_t fsm;
    mock_t m;
    uint32_t now = 1000;

    fsm_setup(&fsm, &m, true);
    axk_wifi_fsm_event(&fsm, AXK_WIFI_FSM_EVT_START, now);
    axk_wifi_fsm_tick(&fsm, now);
    axk_wifi_fsm_event(&fsm, AXK_WIFI_FSM_EVT_GOT_IP, now + 100);
    assert(fsm.state == AXK_WIFI_FSM_ONLINE);
    assert(m.connect_count == 1);

    now = 2000;
    axk_wifi_fsm_event(&fsm, AXK_WIFI_FSM_EVT_LINK_DOWN, now);
    assert(fsm.state == AXK_WIFI_FSM_LOST);
    assert(m.rtc_lost_count == 1);
    assert(m.status_lost_count == 1);

    axk_wifi_fsm_tick(&fsm, now + 500);
    assert(fsm.state == AXK_WIFI_FSM_LOST);

    axk_wifi_fsm_tick(&fsm, now + AXK_WIFI_LOST_DEBOUNCE_MS);
    assert(fsm.state == AXK_WIFI_FSM_WAIT);

    axk_wifi_fsm_tick(&fsm, now + AXK_WIFI_LOST_DEBOUNCE_MS);
    assert(m.prompt7_count == 1);
    assert(fsm.prompt7_waiting);

    axk_wifi_fsm_tick(&fsm, now + AXK_WIFI_LOST_DEBOUNCE_MS + 100);
    assert(fsm.state == AXK_WIFI_FSM_ATTEMPT);
    assert(fsm.attempt == 1);
    assert(m.connect_count == 2);

    printf("  PASS: 断链确认、7 号起播、首次重连\n");
}

/* 尝试失败后按 5/10 秒退避 */
static void test_attempt_backoff(void)
{
    axk_wifi_fsm_t fsm;
    mock_t m;
    uint32_t now = 2000;

    fsm_setup(&fsm, &m, true);
    axk_wifi_fsm_event(&fsm, AXK_WIFI_FSM_EVT_START, 0);
    axk_wifi_fsm_tick(&fsm, 0);
    axk_wifi_fsm_event(&fsm, AXK_WIFI_FSM_EVT_GOT_IP, 100);
    axk_wifi_fsm_event(&fsm, AXK_WIFI_FSM_EVT_LINK_DOWN, now);
    axk_wifi_fsm_tick(&fsm, now + AXK_WIFI_LOST_DEBOUNCE_MS);
    axk_wifi_fsm_tick(&fsm, now + AXK_WIFI_LOST_DEBOUNCE_MS);
    axk_wifi_fsm_tick(&fsm, now + AXK_WIFI_LOST_DEBOUNCE_MS + 100);
    assert(fsm.state == AXK_WIFI_FSM_ATTEMPT);

    now = now + AXK_WIFI_LOST_DEBOUNCE_MS + 1000;
    axk_wifi_fsm_event(&fsm, AXK_WIFI_FSM_EVT_LINK_DOWN, now);
    assert(fsm.state == AXK_WIFI_FSM_WAIT);
    assert(fsm.attempt == 1);

    /* 第一次失败等待 5 秒 */
    axk_wifi_fsm_tick(&fsm, now + 4000);
    assert(fsm.state == AXK_WIFI_FSM_WAIT);
    axk_wifi_fsm_tick(&fsm, now + 5000);
    assert(fsm.state == AXK_WIFI_FSM_ATTEMPT);
    assert(fsm.attempt == 2);

    /* 第二次失败等待 10 秒 */
    now += 6000;
    axk_wifi_fsm_event(&fsm, AXK_WIFI_FSM_EVT_LINK_DOWN, now);
    assert(fsm.state == AXK_WIFI_FSM_WAIT);
    axk_wifi_fsm_tick(&fsm, now + 9000);
    assert(fsm.state == AXK_WIFI_FSM_WAIT);
    axk_wifi_fsm_tick(&fsm, now + 10000);
    assert(fsm.state == AXK_WIFI_FSM_ATTEMPT);
    assert(fsm.attempt == 3);

    printf("  PASS: 尝试失败按 5/10 秒退避\n");
}

/* 旧事件（早于本次尝试起始）不重复计数 */
static void test_late_event_ignored(void)
{
    axk_wifi_fsm_t fsm;
    mock_t m;

    fsm_setup(&fsm, &m, true);
    axk_wifi_fsm_event(&fsm, AXK_WIFI_FSM_EVT_START, 1000);
    axk_wifi_fsm_tick(&fsm, 1000);
    assert(fsm.state == AXK_WIFI_FSM_ATTEMPT);

    axk_wifi_fsm_event(&fsm, AXK_WIFI_FSM_EVT_LINK_DOWN, 900);
    assert(fsm.state == AXK_WIFI_FSM_ATTEMPT);

    axk_wifi_fsm_event(&fsm, AXK_WIFI_FSM_EVT_LINK_DOWN, 1100);
    assert(fsm.state == AXK_WIFI_FSM_WAIT);

    printf("  PASS: 旧断开事件被忽略\n");
}

/* 7 号重播间隔不小于 30 秒 */
static void test_prompt7_repeat_interval(void)
{
    axk_wifi_fsm_t fsm;
    mock_t m;

    fsm_setup(&fsm, &m, true);
    fsm.state = AXK_WIFI_FSM_WAIT;
    fsm.state_deadline_ms = 200000;
    fsm.last_7_ms = 1000;
    fsm.prompt7_waiting = false;

    axk_wifi_fsm_tick(&fsm, 1000 + AXK_WIFI_PROMPT_7_REPEAT_MS - 1);
    assert(m.prompt7_count == 0);

    axk_wifi_fsm_tick(&fsm, 1000 + AXK_WIFI_PROMPT_7_REPEAT_MS);
    assert(m.prompt7_count == 1);

    printf("  PASS: 7 号重播间隔不小于 %u ms\n",
           (unsigned)AXK_WIFI_PROMPT_7_REPEAT_MS);
}

/* 第 10 次尝试失败播一次 21，之后不再连接 */
static void test_giveup_once(void)
{
    axk_wifi_fsm_t fsm;
    mock_t m;
    uint32_t now = 0;
    int i;

    fsm_setup(&fsm, &m, true);
    axk_wifi_fsm_event(&fsm, AXK_WIFI_FSM_EVT_START, now);
    axk_wifi_fsm_tick(&fsm, now);
    assert(fsm.state == AXK_WIFI_FSM_ATTEMPT);

    for (i = 0; i < AXK_WIFI_MAX_RETRY_COUNT; i++) {
        int guard = 0;

        assert(fsm.state == AXK_WIFI_FSM_ATTEMPT);
        now += 1000;
        axk_wifi_fsm_event(&fsm, AXK_WIFI_FSM_EVT_LINK_DOWN, now);
        if (i == AXK_WIFI_MAX_RETRY_COUNT - 1) {
            break;
        }
        while (fsm.state != AXK_WIFI_FSM_ATTEMPT && guard < 120000) {
            now += 1000;
            axk_wifi_fsm_tick(&fsm, now);
            guard += 1000;
        }
    }

    assert(fsm.state == AXK_WIFI_FSM_GIVEUP);
    assert(m.prompt21_count == 1);
    assert(m.connect_count == AXK_WIFI_MAX_RETRY_COUNT);
    assert(m.status_giveup_count == 1);

    now += 5000;
    axk_wifi_fsm_event(&fsm, AXK_WIFI_FSM_EVT_LINK_DOWN, now);
    axk_wifi_fsm_tick(&fsm, now);
    assert(fsm.state == AXK_WIFI_FSM_GIVEUP);
    assert(m.connect_count == AXK_WIFI_MAX_RETRY_COUNT);
    assert(m.prompt21_count == 1);

    printf("  PASS: 10 次尝试后播一次 21 并停止\n");
}

/* 用户主动断开：不重连 */
static void test_user_disconnect(void)
{
    axk_wifi_fsm_t fsm;
    mock_t m;

    fsm_setup(&fsm, &m, true);
    axk_wifi_fsm_event(&fsm, AXK_WIFI_FSM_EVT_START, 0);
    axk_wifi_fsm_tick(&fsm, 0);
    axk_wifi_fsm_event(&fsm, AXK_WIFI_FSM_EVT_GOT_IP, 100);

    axk_wifi_fsm_event(&fsm, AXK_WIFI_FSM_EVT_USER_DISCONNECT, 200);
    assert(fsm.state == AXK_WIFI_FSM_STOPPED);
    assert(m.rtc_lost_count == 1);

    axk_wifi_fsm_event(&fsm, AXK_WIFI_FSM_EVT_LINK_DOWN, 300);
    axk_wifi_fsm_tick(&fsm, 400);
    assert(fsm.state == AXK_WIFI_FSM_STOPPED);
    assert(m.connect_count == 1);

    printf("  PASS: 用户主动断开后不重连\n");
}

/* 配网进入/退出：清零计数，退出后重新连接 */
static void test_provisioning_reset(void)
{
    axk_wifi_fsm_t fsm;
    mock_t m;

    fsm_setup(&fsm, &m, true);
    axk_wifi_fsm_event(&fsm, AXK_WIFI_FSM_EVT_START, 0);
    axk_wifi_fsm_tick(&fsm, 0);
    axk_wifi_fsm_event(&fsm, AXK_WIFI_FSM_EVT_GOT_IP, 100);
    assert(m.connect_count == 1);

    axk_wifi_fsm_event(&fsm, AXK_WIFI_FSM_EVT_PROV_ENTER, 200);
    assert(fsm.state == AXK_WIFI_FSM_PROV);
    assert(fsm.attempt == 0);

    axk_wifi_fsm_event(&fsm, AXK_WIFI_FSM_EVT_LINK_DOWN, 300);
    axk_wifi_fsm_tick(&fsm, 400);
    assert(fsm.state == AXK_WIFI_FSM_PROV);
    assert(m.connect_count == 1);

    axk_wifi_fsm_set_credentials(&fsm, true);
    axk_wifi_fsm_set_link_up(&fsm, false);
    axk_wifi_fsm_event(&fsm, AXK_WIFI_FSM_EVT_PROV_EXIT, 500);
    assert(fsm.state == AXK_WIFI_FSM_CONNECTING);
    axk_wifi_fsm_tick(&fsm, 500);
    assert(fsm.state == AXK_WIFI_FSM_ATTEMPT);
    assert(fsm.attempt == 1);
    assert(m.connect_count == 2);

    printf("  PASS: 配网进入清零计数、退出后重新连接\n");
}

/* 配网退出时链路仍在线：直接回 ONLINE，不重复发起连接 */
static void test_provisioning_exit_online(void)
{
    axk_wifi_fsm_t fsm;
    mock_t m;

    fsm_setup(&fsm, &m, true);
    axk_wifi_fsm_event(&fsm, AXK_WIFI_FSM_EVT_START, 0);
    axk_wifi_fsm_tick(&fsm, 0);
    axk_wifi_fsm_event(&fsm, AXK_WIFI_FSM_EVT_GOT_IP, 100);
    axk_wifi_fsm_event(&fsm, AXK_WIFI_FSM_EVT_PROV_ENTER, 200);
    axk_wifi_fsm_event(&fsm, AXK_WIFI_FSM_EVT_GOT_IP, 300);
    assert(fsm.state == AXK_WIFI_FSM_PROV);

    axk_wifi_fsm_set_credentials(&fsm, true);
    axk_wifi_fsm_set_link_up(&fsm, true);
    axk_wifi_fsm_event(&fsm, AXK_WIFI_FSM_EVT_PROV_EXIT, 400);
    assert(fsm.state == AXK_WIFI_FSM_ONLINE);
    assert(m.connect_count == 1);

    printf("  PASS: 配网退出时已在线直接回 ONLINE\n");
}

/* 7 号播完后等设备空闲；超过 guard 仍忙则继续连接 */
static void test_audio_guard(void)
{
    axk_wifi_fsm_t fsm;
    mock_t m;

    fsm_setup(&fsm, &m, true);
    m.audio_busy = true;
    fsm.state = AXK_WIFI_FSM_WAIT;
    fsm.state_deadline_ms = 0;
    fsm.last_7_ms = 0;
    fsm.wait_ms = AXK_WIFI_RETRY_MIN_MS;

    axk_wifi_fsm_tick(&fsm, 1000);
    assert(m.prompt7_count == 1);
    assert(fsm.state == AXK_WIFI_FSM_WAIT);

    axk_wifi_fsm_tick(&fsm, 2000);
    assert(fsm.state == AXK_WIFI_FSM_WAIT);

    axk_wifi_fsm_tick(&fsm, 1000 + AXK_WIFI_PROMPT_GUARD_MS);
    assert(fsm.state == AXK_WIFI_FSM_ATTEMPT);
    assert(m.connect_count == 1);

    printf("  PASS: 提示音忙时最多等 guard，随后继续连接\n");
}

int test_wifi_fsm(void)
{
    test_start_online();
    test_no_credentials();
    test_outage_prompt_and_attempt();
    test_attempt_backoff();
    test_late_event_ignored();
    test_prompt7_repeat_interval();
    test_giveup_once();
    test_user_disconnect();
    test_provisioning_reset();
    test_provisioning_exit_online();
    test_audio_guard();
    return 0;
}
