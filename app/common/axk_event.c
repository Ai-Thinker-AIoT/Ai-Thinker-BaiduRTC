/**
 * @file      axk_event.c
 * @brief     应用层事件总线实现
 * @author    Master-Yang
 * @date      2026-08-24
 * @version   1.0.0
 *
 * 静态订阅注册表 + 同步分发。内存账：16 条 × (id+cb+arg) ≈ 200B RAM，
 * 零动态内存。发布禁止在 ISR 上下文调用。
 */

#include <stddef.h>

#include "axk_event.h"

/* 订阅项 */
typedef struct {
    axk_event_id_t id;   /* 事件 ID */
    axk_event_cb_t cb;   /* 回调 */
    void *arg;           /* 回调参数 */
} event_sub_t;

/* 静态订阅表 */
static event_sub_t s_subs[AXK_EVENT_MAX_SUBSCRIBERS];
static uint8_t s_sub_count = 0;

/**
 * @brief 订阅事件（同键去重，幂等）。
 */
int axk_event_subscribe(axk_event_id_t id, axk_event_cb_t cb, void *arg)
{
    int i;

    if (cb == NULL || id >= AXK_EVENT_COUNT) {
        return -2;
    }
    for (i = 0; i < s_sub_count; i++) {
        if (s_subs[i].id == id && s_subs[i].cb == cb &&
            s_subs[i].arg == arg) {
            return 0; /* 已订阅 */
        }
    }
    if (s_sub_count >= AXK_EVENT_MAX_SUBSCRIBERS) {
        return -1; /* 表满 */
    }
    s_subs[s_sub_count].id = id;
    s_subs[s_sub_count].cb = cb;
    s_subs[s_sub_count].arg = arg;
    s_sub_count++;
    return 0;
}

/**
 * @brief 取消订阅。
 */
int axk_event_unsubscribe(axk_event_id_t id, axk_event_cb_t cb, void *arg)
{
    int i;

    if (cb == NULL || id >= AXK_EVENT_COUNT) {
        return -2;
    }
    for (i = 0; i < s_sub_count; i++) {
        if (s_subs[i].id == id && s_subs[i].cb == cb &&
            s_subs[i].arg == arg) {
            /* 尾项前移，保持表紧凑 */
            s_subs[i] = s_subs[s_sub_count - 1];
            s_sub_count--;
            return 0;
        }
    }
    return -1;
}

/**
 * @brief 发布事件（同步分发，禁止 ISR 上下文调用）。
 */
void axk_event_publish(axk_event_id_t id, const void *payload)
{
    int i;

    if (id >= AXK_EVENT_COUNT) {
        return;
    }
    for (i = 0; i < s_sub_count; i++) {
        if (s_subs[i].id == id) {
            s_subs[i].cb(id, payload, s_subs[i].arg);
        }
    }
}
