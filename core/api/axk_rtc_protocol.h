/**
 * @file    axk_rtc_protocol.h
 * @brief   百度 RTC WebSocket 前缀协议解析器，用于 LLM 交互。
 * @author  Master-Yang
 * @date    2026-07-21
 * @version 1.0.0
 *
 * 协议来源：https://cloud.baidu.com/doc/RTC/s/sm9qgxvfq
 *
 * 消息类别：
 *   [E]: 事件消息（双向）  - License/abort/TTS 状态等。
 *   [Q]: ASR 识别结果       - 服务器到客户端
 *   [A]: LLM 回答           - 服务器到客户端
 *   [T]: 文本提问           - 客户端到服务器
 *   [F]: FunctionCall       - 双向
 *   [B]: 中止命令           - 客户端到服务器
 *   Binary: PCM 音频        - 双向（无前缀）
 */

#ifndef AXK_RTC_PROTOCOL_H
#define AXK_RTC_PROTOCOL_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#include "axk_pal/axk_pal_platform_check.h"

#ifdef __cplusplus
extern "C" {
#endif

/*===========================================================================
 * 协议常量
 *===========================================================================*/

/* --- 前缀标识 --- */
#define AXK_RTC_PREFIX_EVENT       "[E]:"
#define AXK_RTC_PREFIX_QUESTION    "[Q]:"
#define AXK_RTC_PREFIX_ANSWER      "[A]:"
#define AXK_RTC_PREFIX_TEXT        "[T]:"
#define AXK_RTC_PREFIX_TTS         "[TTS]:"
#define AXK_RTC_PREFIX_BREAK       "[B]:"
#define AXK_RTC_PREFIX_FUNC_CALL   "[F]:"
#define AXK_RTC_PREFIX_SET         "[SET]:"
#define AXK_RTC_PREFIX_OP          "[OP]:"

/* --- ASR 结果 [Q]: 子类型 --- */
#define AXK_RTC_ASR_MID_PREFIX        "[Q]:[M]:"
#define AXK_RTC_ASR_FIN_APPEND        "[Q]:[C]:"
#define AXK_RTC_ASR_MID_APPEND        "[Q]:[M]:[C]:"

/* --- LLM 回答 [A]: 子类型 --- */
#define AXK_RTC_ANSWER_MID_PREFIX     "[A]:[M]:"
#define AXK_RTC_ANSWER_HINT_PREFIX    "[A]:[H]:"

/* --- 事件 [E]: 子类型 --- */
#define AXK_RTC_EVT_VOICE_COMING      "[E]:[VOICE_COMING]"
#define AXK_RTC_EVT_VOICE_DISAPPEAR   "[E]:[VOICE_DISAPPEAR]"
#define AXK_RTC_EVT_TTS_BEGIN         "[E]:[TTS_BEGIN_SPEAKING]"
#define AXK_RTC_EVT_TTS_END           "[E]:[TTS_END_SPEAKING]"
#define AXK_RTC_EVT_PLAY_AUDIO        "[E]:[PLAY_AUDIO]"
#define AXK_RTC_EVT_PLAY_AUDIO_CONTENT "[E]:[PLAY_AUDIO_CONTENT]"
#define AXK_RTC_EVT_UPLOAD_IMAGE      "[E]:[UPLOAD_IMAGE]"
#define AXK_RTC_EVT_CONID             "[E]:[CONID]:"
#define AXK_RTC_EVT_AGENTID           "[E]:[AGENTID]:"
#define AXK_RTC_EVT_MEDIA_READY       "[E]:[MEDIA]:[READY]:"
#define AXK_RTC_EVT_TAG_MSG           "[E]:[TAG_MSG]:"
#define AXK_RTC_EVT_MEDIA_GENERATE    "[E]:[MEDIA_GENERATE_RESULT]:"

/* --- License 认证 [E]: 子类型 --- */
#define AXK_RTC_LIC_MUST              "[E]:[LIC]:[MUST]"
#define AXK_RTC_LIC_ACTIVE            "[E]:[LIC]:[ACTIVE]:"
#define AXK_RTC_LIC_RES_PASS          "[E]:[LIC]:[RES]:[PASS]:"
#define AXK_RTC_LIC_RES_FAILED        "[E]:[LIC]:[RES]:[FAILED]:"

/* --- 音乐事件 --- */
#define AXK_RTC_REMOTE_PLAYER_BEGIN   "[E]:[REMOTE_PLAYER_BEGIN]"
#define AXK_RTC_REMOTE_PLAYER_END     "[E]:[REMOTE_PLAYER_END]"
#define AXK_RTC_REMOTE_PLAYER_STOP    "[E]:[CMD]:[REMOTE_PLAYER]:[STOP]"  /* 云音乐停止播放客户端指令(百度文档确认) */
#define AXK_RTC_REMOTE_PLAYER_PAUSE   "[E]:[CMD]:[REMOTE_PLAYER]:[PAUSE]"
#define AXK_RTC_REMOTE_PLAYER_RESUME  "[E]:[CMD]:[REMOTE_PLAYER]:[RESUME]"

/* --- 中止 [B]: 子类型 --- */
#define AXK_RTC_BREAK_BEGIN           "[B]:[BEGIN]:"
#define AXK_RTC_BREAK_END             "[B]:[END]"

/* --- 设置 [SET]: 子类型 --- */
#define AXK_RTC_SET_DEVICE_INFO       "[SET]:[DEVICE_INFO]:"
#define AXK_RTC_SET_AUTO_INT_TRUE     "[SET]:[AUTO_INT]:[TRUE]"
#define AXK_RTC_SET_AUTO_INT_FALSE    "[SET]:[AUTO_INT]:[FALSE]"

/* --- 音频参数 --- */
#define AXK_RTC_AUDIO_SAMPLE_RATE     16000
#define AXK_RTC_AUDIO_BITS            16
#define AXK_RTC_AUDIO_CHANNELS        1
#define AXK_RTC_AUDIO_FRAME_MS        20
#define AXK_RTC_AUDIO_FRAME_SIZE      640   /* 16000*2/1000*20 = 640 bytes */
#define AXK_RTC_AUDIO_SAMPLES         320   /* 640/2 = 320 samples */

/* --- 下行 PCM 分块（半帧）--- */
#define AXK_VB6824_PCM_CHUNK_SIZE           320   /* 10ms PCM = 320 bytes */
#define AXK_VB6824_PCM_CHUNK_MS             10

/*===========================================================================
 * 枚举
 *===========================================================================*/

/** 消息类型。 */
typedef enum {
    AXK_RTC_MSG_UNKNOWN = 0,
    AXK_RTC_MSG_EVENT,          /* [E]: 事件 */
    AXK_RTC_MSG_QUESTION,       /* [Q]: ASR 结果 */
    AXK_RTC_MSG_ANSWER,         /* [A]: LLM 回答 */
    AXK_RTC_MSG_AUDIO_BIN,      /* 二进制 PCM 音频 */
} axk_rtc_msg_type_t;

/** 事件类型（由 [E]: 消息解析得到）。 */
typedef enum {
    AXK_EVT_UNKNOWN = 0,
    AXK_EVT_LIC_MUST,           /* License 挑战 */
    AXK_EVT_LIC_RES_PASS,       /* License 校验通过 */
    AXK_EVT_LIC_RES_FAILED,     /* License 校验失败 */
    AXK_EVT_VOICE_COMING,       /* 用户开始说话 */
    AXK_EVT_VOICE_DISAPPEAR,    /* 用户停止说话 */
    AXK_EVT_TTS_BEGIN,          /* TTS 播放开始 */
    AXK_EVT_TTS_END,            /* TTS 播放结束 */
    AXK_EVT_MEDIA_READY,        /* 媒体通道就绪 */
    AXK_EVT_PLAY_AUDIO,         /* 端播放音频链接 */
    AXK_EVT_PLAY_AUDIO_CONTENT, /* 云播放资源信息（音乐预告） */
    AXK_EVT_CONID,              /* 会话 ID */
    AXK_EVT_AGENTID,            /* Agent ID */
    AXK_EVT_REMOTE_PLAYER_BEGIN,/* 音乐开始播放 */
    AXK_EVT_REMOTE_PLAYER_END,  /* 音乐播放结束 */
    AXK_EVT_TAG_MSG,            /* 自定义标签 */
    AXK_EVT_MEDIA_GENERATE,     /* 图片生成结果 */
    AXK_EVT_INT_WORD_HIT,       /* 云端打断词命中 */
} axk_rtc_event_t;

/** ASR 结果类型。 */
typedef enum {
    AXK_ASR_FINAL = 0,          /* [Q]: 最终结果 */
    AXK_ASR_MID,                /* [Q]:[M]: 中间结果 */
    AXK_ASR_FIN_APPEND,         /* [Q]:[C]: 最终追加 */
    AXK_ASR_MID_APPEND,         /* [Q]:[M]:[C]: 中间追加 */
} axk_rtc_asr_type_t;

/** LLM 回答类型。 */
typedef enum {
    AXK_ANSWER_FINAL = 0,       /* [A]: 最终回答 */
    AXK_ANSWER_MID,             /* [A]:[M]: 中间回答（流式） */
    AXK_ANSWER_HINT,            /* [A]:[H]: 提示语 */
} axk_rtc_answer_type_t;

/** 连接状态。 */
typedef enum {
    AXK_RTC_STATE_DISCONNECTED = 0,
    AXK_RTC_STATE_CONNECTING,
    AXK_RTC_STATE_LICENSING,      /* 等待 License 校验 */
    AXK_RTC_STATE_READY,          /* 就绪，可进行对话 */
    AXK_RTC_STATE_ERROR,
} axk_rtc_state_t;

/** 对话状态。 */
typedef enum {
    AXK_RTC_DIALOG_IDLE = 0,      /* 空闲 */
    AXK_RTC_DIALOG_LISTENING,     /* 用户正在说话（VAD 检测到语音） */
    AXK_RTC_DIALOG_THINKING,      /* LLM 正在思考/响应 */
    AXK_RTC_DIALOG_SPEAKING,      /* TTS 正在播放 */
} axk_rtc_dialog_state_t;

/*===========================================================================
 * 数据结构
 *===========================================================================*/

/** 解析后的消息。 */
typedef struct {
    axk_rtc_msg_type_t type;
    axk_rtc_event_t event;          /* type==EVENT 时有效 */
    axk_rtc_asr_type_t asr_type;    /* type==QUESTION 时有效 */
    axk_rtc_answer_type_t ans_type; /* type==ANSWER 时有效 */
    const char *text;                 /* 文本内容指针（指向 payload 内部） */
    size_t text_len;                  /* 文本长度 */
    const uint8_t *audio_data;        /* 音频数据指针 */
    size_t audio_len;                 /* 音频数据长度 */
    bool is_final;                    /* ASR/回答是否为最终结果 */
} axk_rtc_message_t;

/** 百度 RTC 配置。 */
typedef struct {
    char app_id[64];
    char license_key[64];
#if AXK_USE_METHOD_2
    char ak[64];                    /* 方式二：Access Key */
    char sk[64];                    /* 方式二：Secret Key */
#else
    char instance_id[128];          /* 方式一：aiAgentInstanceId */
    char token[256];                /* 方式一：context.token */
#endif
    char server_url[2048];          /* 完整连接 URL（含 URL 编码后的 cfg） */
} axk_rtc_config_t;

/** 事件回调（参考 ESP32-S3 BaiduChatAgentEvent）。 */
typedef struct {
    void (*on_state_change)(axk_rtc_state_t state);
    void (*on_dialog_state)(axk_rtc_dialog_state_t state);
    void (*on_asr_result)(const char *text, size_t len, bool final);
    void (*on_answer)(const char *text, size_t len, bool final);
    void (*on_audio_data)(const uint8_t *data, size_t len);
    void (*on_license_result)(bool passed);
    void (*on_error)(const char *err_msg);
} axk_rtc_event_callbacks_t;

/*===========================================================================
 * 协议解析 API
 *===========================================================================*/

/**
 * @brief 解析 WebSocket TEXT 消息中的百度 RTC 协议。
 * @param[in]  payload  WebSocket 文本消息。
 * @param[in]  len      消息长度。
 * @param[out] msg      输出：解析结果（内部指针指向 payload，不拷贝）。
 * @return 消息类型；无法识别时返回 AXK_RTC_MSG_UNKNOWN。
 * @retval AXK_RTC_MSG_EVENT     事件消息。
 * @retval AXK_RTC_MSG_QUESTION  ASR 结果。
 * @retval AXK_RTC_MSG_ANSWER    LLM 回答。
 * @retval AXK_RTC_MSG_UNKNOWN   无法识别或二进制消息。
 * @note   msg->text 与 msg->audio_data 指向 payload 内部；请勿单独释放。
 * @see    axk_protocol_parse_event_type()
 */
axk_rtc_msg_type_t axk_protocol_parse_text(const char *payload, size_t len, axk_rtc_message_t *msg);

/**
 * @brief 从 [E]: 消息解析事件类型。
 * @param[in]  msg  已解析的消息（type 必须为 AXK_RTC_MSG_EVENT）。
 * @return 事件类型。
 * @retval AXK_EVT_LIC_MUST     License 挑战。
 * @retval AXK_EVT_LIC_RES_PASS License 校验通过。
 * @retval AXK_EVT_UNKNOWN      无法识别的事件前缀。
 * @note   仅在 axk_protocol_parse_text() 返回 AXK_RTC_MSG_EVENT 后调用。
 * @see    axk_protocol_parse_text(), axk_rtc_event_t
 */
axk_rtc_event_t axk_protocol_parse_event_type(const axk_rtc_message_t *msg);

/*===========================================================================
 * 消息构建 API
 *===========================================================================*/

/**
 * @brief 构建 License 激活消息。
 *        格式：[E]:[LIC]:[ACTIVE]:{"devId":"...","uId":"...","licKey":"..."}
 * @param[out]  buf       输出缓冲区。
 * @param[in]   buf_size  缓冲区大小。
 * @param[in]   dev_id    设备 ID 字符串。
 * @param[in]   u_id      用户 ID 字符串。
 * @param[in]   lic_key   License 密钥字符串。
 * @return 成功返回 0，失败返回 <0。
 * @retval  0 成功。
 * @retval -1 缓冲区太小。
 * @note    必须是 WebSocket 连接后发送的第一条消息。
 * @see     axk_protocol_build_device_info()
 */
int axk_protocol_build_license_active(char *buf, size_t buf_size,
                                    const char *dev_id, const char *u_id,
                                    const char *lic_key);

/**
 * @brief 构建设备信息消息。
 *        格式：[SET]:[DEVICE_INFO]:{"os":"rtos","soc":"<AXK_RTC_DEVICE_SOC>","model":"<AXK_RTC_DEVICE_MODEL>","user_id":"..."}
 *        soc/model 由芯片档案定义（AXK_RTC_DEVICE_SOC / AXK_RTC_DEVICE_MODEL）。
 * @param[out]  buf       输出缓冲区。
 * @param[in]   buf_size  缓冲区大小。
 * @param[in]   user_id   用户 ID 字符串。
 * @return 成功返回 0，失败返回 <0。
 * @retval  0 成功。
 * @retval -1 缓冲区太小。
 * @note    License 激活后发送，用于标识设备能力。
 * @see     axk_protocol_build_license_active()
 */
int axk_protocol_build_device_info(char *buf, size_t buf_size, const char *user_id);

/**
 * @brief 构建文本查询消息。
 *        格式：[T]:<text>
 * @param[out]  buf       输出缓冲区。
 * @param[in]   buf_size  缓冲区大小。
 * @param[in]   text      UTF-8 文本查询。
 * @return 成功返回 0，失败返回 <0。
 * @retval  0 成功。
 * @retval -1 缓冲区太小或 text 为 NULL。
 * @note    文本直接追加在前缀之后，不做转义。
 * @see     axk_protocol_build_tts_play()
 */
int axk_protocol_build_text_query(char *buf, size_t buf_size, const char *text);

/**
 * @brief 构建 TTS 直接播放消息。
 *        格式：[TTS]:<text>
 * @param[out]  buf       输出缓冲区。
 * @param[in]   buf_size  缓冲区大小。
 * @param[in]   text      用于 TTS 播放的 UTF-8 文本。
 * @return 成功返回 0，失败返回 <0。
 * @retval  0 成功。
 * @retval -1 缓冲区太小或 text 为 NULL。
 * @note    服务器直接返回音频，绕过 LLM 流水线。
 * @see     axk_protocol_build_text_query()
 */
int axk_protocol_build_tts_play(char *buf, size_t buf_size, const char *text);

/**
 * @brief 构建中止（打断）消息。
 *        格式：[B]:
 * @param[out]  buf       输出缓冲区。
 * @param[in]   buf_size  缓冲区大小。
 * @return 成功返回 0，失败返回 <0。
 * @retval  0 成功。
 * @retval -1 缓冲区太小。
 * @note    立即中止正在进行的 TTS 与 ASR 流水线。
 * @see     axk_protocol_build_abort_delay(), axk_protocol_build_abort_end()
 */
int axk_protocol_build_abort(char *buf, size_t buf_size);

/**
 * @brief 构建延迟中止消息。
 *        格式：[B]:[BEGIN]:<delay_ms>
 * @param[out]  buf       输出缓冲区。
 * @param[in]   buf_size  缓冲区大小。
 * @param[in]   delay_ms  延迟时间（毫秒）。
 * @return 成功返回 0，失败返回 <0。
 * @retval  0 成功。
 * @retval -1 缓冲区太小。
 * @note   以可配置的延迟窗口开始一次中止流程。
 * @see     axk_protocol_build_abort(), axk_protocol_build_abort_end()
 */
int axk_protocol_build_abort_delay(char *buf, size_t buf_size, int delay_ms);

/**
 * @brief 构建中止结束消息。
 *        格式：[B]:[END]
 * @param[out]  buf       输出缓冲区。
 * @param[in]   buf_size  缓冲区大小。
 * @return 成功返回 0，失败返回 <0。
 * @retval  0 成功。
 * @retval -1 缓冲区太小。
 * @note   完成一次延迟中止流程。
 * @see     axk_protocol_build_abort_delay()
 */
int axk_protocol_build_abort_end(char *buf, size_t buf_size);

/**
 * @brief 构建连接 URL。
 *        格式：wss://rtc-aiotgw.exp.bcelive.com/v1/realtime?a=<appid>&ak=<ak>&sk=<sk>&ac=raw16k
 * @param[in]   cfg       百度 RTC 配置。
 * @param[out]  url_out   输出 URL 缓冲区。
 * @param[in]   url_size  URL 缓冲区大小。
 * @return 成功返回 0，失败返回 <0。
 * @retval  0 成功。
 * @retval -1 缓冲区太小或配置无效。
 * @note    对所有查询参数做 URL 编码；调用方须确保 url_out 足够大。
 * @see     axk_rtc_config_t
 */
int axk_protocol_build_url(const axk_rtc_config_t *cfg, char *url_out, size_t url_size);

#ifdef __cplusplus
}
#endif

#endif /* AXK_RTC_PROTOCOL_H */
