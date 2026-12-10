/**
 * @file      axk_event.h
 * @brief     应用层事件总线 —— 轻量发布/订阅
 * @author    Master-Yang
 * @date      2026-08-21
 * @version   1.0.0
 *
 * 用途：让 modules（MCP/AT）与 features（屏幕等）观察核心事件，
 * 而不修改核心代码。
 *
 * 内存约束（资源受限目标，如 276KB RAM）：
 * - 静态订阅注册表（编译期上限 AXK_EVENT_MAX_SUBSCRIBERS），零动态内存；
 * - 载荷按指针传递，发布不拷贝；
 * - 同步分发，无队列分配。
 *
 * 纪律：
 * - publish 禁止在 ISR 上下文调用；
 * - 订阅者回调禁止阻塞 / 长时间持锁；
 * - 载荷中的指针指向发布者缓冲区，订阅者不得保存（发布者可能复用）；
 * - 事件与载荷集中定义于本文件，禁止外部自定义事件。
 */

#ifndef AXK_EVENT_H
#define AXK_EVENT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* 订阅表上限（编译期静态分配，约 16 × 12B ≈ 200B RAM） */
#define AXK_EVENT_MAX_SUBSCRIBERS 16

/* 事件 ID */
typedef enum {
    AXK_EVENT_SESSION_STATE,  /* 会话状态变化 */
    AXK_EVENT_WAKE,           /* 唤醒触发 */
    AXK_EVENT_ASR_TEXT,       /* ASR 回显文本 */
    AXK_EVENT_LLM_TEXT,       /* LLM 逐句文本（begin/end 语义） */
    AXK_EVENT_CONN_STATE,     /* 云端连接状态 */
    AXK_EVENT_OTA_STATE,      /* OTA 状态 */
    AXK_EVENT_PROV_STATE,     /* 配网状态 */
    AXK_EVENT_VOLUME,         /* 音量变化 */
    AXK_EVENT_LED,            /* LED 指示请求 */
    AXK_EVENT_STATUS,         /* 调试/产测状态文本透传 */
    AXK_EVENT_VOICE_CMD,      /* 7014 离线设备命令（命令 ID + tool/action） */
    AXK_EVENT_MCP_RESPONSE,   /* MCU 对 mcp_set 的执行应答（mcp-responsive） */
    AXK_EVENT_COUNT,
} axk_event_id_t;

/* 会话状态 */
typedef enum {
    AXK_SESSION_IDLE,
    AXK_SESSION_LISTENING,
    AXK_SESSION_THINKING,
    AXK_SESSION_SPEAKING,
} axk_session_state_t;

/* 云端连接状态 */
typedef enum {
    AXK_CONN_CONNECTING,
    AXK_CONN_WAIT_PARAM,
    AXK_CONN_READY,
    AXK_CONN_DISCONNECTED,
    AXK_CONN_FAILED,
} axk_conn_state_t;

/* 配网状态 */
typedef enum {
    AXK_PROV_NONE,
    AXK_PROV_START,
} axk_prov_state_t;

/* 事件载荷（按事件 ID 强转；payload 指针指向发布者栈/静态缓冲） */
typedef struct {
    axk_session_state_t state;   /* SESSION_STATE */
} axk_event_session_state_t;

typedef struct {
    const char *text;            /* ASR_TEXT：回显文本（不保存指针） */
    uint16_t    len;
} axk_event_asr_text_t;

typedef struct {
    const char *text;            /* LLM_TEXT：逐句文本（不保存指针） */
    uint16_t    len;
    bool        begin;           /* 句首（对应 MCP Text state:true 语义） */
    bool        end;             /* 句尾（对应 state:false 语义） */
} axk_event_llm_text_t;

typedef struct {
    axk_conn_state_t state;      /* CONN_STATE */
} axk_event_conn_state_t;

typedef struct {
    uint8_t volume;              /* VOLUME：0-100 */
} axk_event_volume_t;

typedef struct {
    axk_prov_state_t state;      /* PROV_STATE：配网状态 */
} axk_event_prov_state_t;

typedef struct {
    const char *text;            /* STATUS：透传文本（发布者为栈/静态缓冲，同步分发） */
    bool        raw;             /* true=裸行输出（横幅等）；false=状态 JSON 包裹 */
} axk_event_status_t;

typedef struct {
    uint8_t     cmd_id;          /* VOICE_CMD：7014 词表 ID（0-40）；在线 set_* 为 0 */
    const char *tool;            /* 外部执行器工具名，如 light/fan */
    const char *action;          /* 动作名，如 on/off */
    const char *text;            /* 识别文本（不保存指针） */
    uint16_t    text_len;
    bool        has_value;       /* set_temp/set_speed/set 等需要数值 */
    int         value;           /* 数值 */
} axk_event_voice_cmd_t;

typedef struct {
    bool ok;                     /* MCP_RESPONSE：true=MCU 执行成功 */
} axk_event_mcp_response_t;

/* 事件回调：运行在发布者上下文（任务级），禁止阻塞 */
typedef void (*axk_event_cb_t)(axk_event_id_t id, const void *payload,
                               void *arg);

/**
 * @brief  订阅事件（可重复调用订阅不同事件；同一 (id, cb, arg) 去重）。
 * @param[in]  id  事件 ID
 * @param[in]  cb  回调（不可为 NULL）
 * @param[in]  arg 回调上下文参数
 * @return  0 成功；负值错误码（表满 -1 / 参数错误 -2）
 */
int axk_event_subscribe(axk_event_id_t id, axk_event_cb_t cb, void *arg);

/**
 * @brief  取消订阅。
 * @param[in]  id  事件 ID
 * @param[in]  cb  回调（不可为 NULL）
 * @param[in]  arg 回调上下文参数（须与订阅时一致）
 * @return  0 成功；负值错误码（未找到 -1）
 */
int axk_event_unsubscribe(axk_event_id_t id, axk_event_cb_t cb, void *arg);

/**
 * @brief  发布事件（同步分发；禁止在 ISR 上下文调用）。
 * @param[in]  id      事件 ID
 * @param[in]  payload 事件载荷指针（无载荷事件传 NULL）
 */
void axk_event_publish(axk_event_id_t id, const void *payload);

#endif /* AXK_EVENT_H */
