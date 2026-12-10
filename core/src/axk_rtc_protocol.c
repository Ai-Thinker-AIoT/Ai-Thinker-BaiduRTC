/**
 * @file    axk_rtc_protocol.c
 * @brief   百度 RTC 前缀协议解析器实现。
 * @author  Master-Yang
 * @date    2026-07-21
 * @version 1.0.0
 */

#include <stdio.h>
#include <string.h>

#include "axk_config.h"
#include "axk_rtc_protocol.h"

/*===========================================================================
 * 内部工具函数
 *===========================================================================*/

// 检查字符串是否以指定前缀开头。
static inline bool starts_with(const char *payload, size_t len, const char *prefix) {
    size_t prefix_len = strlen(prefix);
    if (len < prefix_len) return false;
    return (strncmp(payload, prefix, prefix_len) == 0);
}

// 提取标记之间的消息体。
static inline void extract_body(const char *payload, size_t len,
                                 const char *prefix,
                                 const char **body, size_t *body_len) {
    size_t prefix_len = strlen(prefix);
    *body = payload + prefix_len;
    *body_len = len - prefix_len;
}

// 对字符串进行 URL 编码（RFC 3986）。
static int url_encode(const char *src, char *dst, size_t dst_size) {
    static const char hex[] = "0123456789ABCDEF";
    size_t si = 0, di = 0;

    while (src[si] != '\0') {
        unsigned char c = (unsigned char)src[si];
        /* RFC 3986 非保留字符：无需编码 */
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' ||
            c == '.' || c == '~') {
            if (di + 1 >= dst_size) return -1;
            dst[di++] = c;
        } else {
            if (di + 3 >= dst_size) return -1;
            dst[di++] = '%';
            dst[di++] = hex[(c >> 4) & 0x0F];
            dst[di++] = hex[c & 0x0F];
        }
        si++;
    }
    dst[di] = '\0';
    return (int)di;
}

#define AXK_RTC_EVT_INT_WORD_HIT       "[E]:[INT_WORD_HIT]"

/*===========================================================================
 * 协议解析
 *===========================================================================*/

// 将服务端下发的文本消息解析为结构化消息。
axk_rtc_msg_type_t axk_protocol_parse_text(const char *payload, size_t len,
                                            axk_rtc_message_t *msg) {
    if (!payload || !msg || len == 0) return AXK_RTC_MSG_UNKNOWN;

    memset(msg, 0, sizeof(*msg));

    /* 事件 [E]: */
    if (starts_with(payload, len, AXK_RTC_PREFIX_EVENT)) {
        msg->type = AXK_RTC_MSG_EVENT;
        msg->event = AXK_EVT_UNKNOWN;
        extract_body(payload, len, AXK_RTC_PREFIX_EVENT, &msg->text, &msg->text_len);

        /* 快速匹配常见事件类型 */
        if (starts_with(payload, len, AXK_RTC_LIC_MUST)) {
            msg->event = AXK_EVT_LIC_MUST;
        } else if (starts_with(payload, len, AXK_RTC_LIC_RES_PASS)) {
            msg->event = AXK_EVT_LIC_RES_PASS;
        } else if (starts_with(payload, len, AXK_RTC_LIC_RES_FAILED)) {
            msg->event = AXK_EVT_LIC_RES_FAILED;
        } else if (starts_with(payload, len, AXK_RTC_EVT_VOICE_COMING)) {
            msg->event = AXK_EVT_VOICE_COMING;
        } else if (starts_with(payload, len, AXK_RTC_EVT_VOICE_DISAPPEAR)) {
            msg->event = AXK_EVT_VOICE_DISAPPEAR;
        } else if (starts_with(payload, len, AXK_RTC_EVT_TTS_BEGIN)) {
            msg->event = AXK_EVT_TTS_BEGIN;
        } else if (starts_with(payload, len, AXK_RTC_EVT_TTS_END)) {
            msg->event = AXK_EVT_TTS_END;
        } else if (starts_with(payload, len, AXK_RTC_EVT_MEDIA_READY)) {
            msg->event = AXK_EVT_MEDIA_READY;
        } else if (starts_with(payload, len, AXK_RTC_EVT_PLAY_AUDIO_CONTENT)) {
            msg->event = AXK_EVT_PLAY_AUDIO_CONTENT;
        } else if (starts_with(payload, len, AXK_RTC_EVT_PLAY_AUDIO)) {
            msg->event = AXK_EVT_PLAY_AUDIO;
        } else if (starts_with(payload, len, AXK_RTC_EVT_CONID)) {
            msg->event = AXK_EVT_CONID;
        } else if (starts_with(payload, len, AXK_RTC_EVT_AGENTID)) {
            msg->event = AXK_EVT_AGENTID;
        } else if (starts_with(payload, len, AXK_RTC_REMOTE_PLAYER_BEGIN)) {
            msg->event = AXK_EVT_REMOTE_PLAYER_BEGIN;
        } else if (starts_with(payload, len, AXK_RTC_REMOTE_PLAYER_END)) {
            msg->event = AXK_EVT_REMOTE_PLAYER_END;
        } else if (starts_with(payload, len, AXK_RTC_EVT_TAG_MSG)) {
            msg->event = AXK_EVT_TAG_MSG;
        } else if (starts_with(payload, len, AXK_RTC_EVT_MEDIA_GENERATE)) {
            msg->event = AXK_EVT_MEDIA_GENERATE;
        } else if (starts_with(payload, len, AXK_RTC_EVT_INT_WORD_HIT)) {
            msg->event = AXK_EVT_INT_WORD_HIT;
        }
        return AXK_RTC_MSG_EVENT;
    }

    /* ASR 识别结果 [Q]: */
    if (starts_with(payload, len, AXK_RTC_PREFIX_QUESTION)) {
        msg->type = AXK_RTC_MSG_QUESTION;
        msg->is_final = true;

        if (starts_with(payload, len, AXK_RTC_ASR_MID_APPEND)) {
            msg->asr_type = AXK_ASR_MID_APPEND;
            msg->is_final = false;
            extract_body(payload, len, AXK_RTC_ASR_MID_APPEND, &msg->text, &msg->text_len);
        } else if (starts_with(payload, len, AXK_RTC_ASR_FIN_APPEND)) {
            msg->asr_type = AXK_ASR_FIN_APPEND;
            extract_body(payload, len, AXK_RTC_ASR_FIN_APPEND, &msg->text, &msg->text_len);
        } else if (starts_with(payload, len, AXK_RTC_ASR_MID_PREFIX)) {
            msg->asr_type = AXK_ASR_MID;
            msg->is_final = false;
            extract_body(payload, len, AXK_RTC_ASR_MID_PREFIX, &msg->text, &msg->text_len);
        } else {
            msg->asr_type = AXK_ASR_FINAL;
            extract_body(payload, len, AXK_RTC_PREFIX_QUESTION, &msg->text, &msg->text_len);
        }
        return AXK_RTC_MSG_QUESTION;
    }

    /* LLM 回答 [A]: */
    if (starts_with(payload, len, AXK_RTC_PREFIX_ANSWER)) {
        msg->type = AXK_RTC_MSG_ANSWER;
        msg->is_final = true;

        if (starts_with(payload, len, AXK_RTC_ANSWER_HINT_PREFIX)) {
            msg->ans_type = AXK_ANSWER_HINT;
            extract_body(payload, len, AXK_RTC_ANSWER_HINT_PREFIX, &msg->text, &msg->text_len);
        } else if (starts_with(payload, len, AXK_RTC_ANSWER_MID_PREFIX)) {
            msg->ans_type = AXK_ANSWER_MID;
            msg->is_final = false;
            extract_body(payload, len, AXK_RTC_ANSWER_MID_PREFIX, &msg->text, &msg->text_len);
        } else {
            msg->ans_type = AXK_ANSWER_FINAL;
            extract_body(payload, len, AXK_RTC_PREFIX_ANSWER, &msg->text, &msg->text_len);
        }
        return AXK_RTC_MSG_ANSWER;
    }

    return AXK_RTC_MSG_UNKNOWN;
}

// 从已解析的消息中提取事件类型。
axk_rtc_event_t axk_protocol_parse_event_type(const axk_rtc_message_t *msg) {
    if (!msg || msg->type != AXK_RTC_MSG_EVENT) return AXK_EVT_UNKNOWN;
    return msg->event;
}

/*===========================================================================
 * 消息构造
 *===========================================================================*/

// 构造许可证激活请求 JSON。
int axk_protocol_build_license_active(char *buf, size_t buf_size,
                                    const char *dev_id, const char *u_id,
                                    const char *lic_key) {
    return snprintf(buf, buf_size,
                    "%s{\"devId\":\"%s\",\"uId\":\"%s\",\"licKey\":\"%s\"}",
                    AXK_RTC_LIC_ACTIVE,
                    dev_id ? dev_id : "",
                    u_id ? u_id : "",
                    lic_key ? lic_key : "");
}

// 构建设备信息上报 JSON。
int axk_protocol_build_device_info(char *buf, size_t buf_size, const char *user_id) {
    return snprintf(buf, buf_size,
                    "%s{\"os\":\"rtos\",\"soc\":\"%s\",\"model\":\"%s\",\"user_id\":\"%s\",\"asr_text_ext\":false}",
                    AXK_RTC_SET_DEVICE_INFO,
                    AXK_RTC_DEVICE_SOC,
                    AXK_RTC_DEVICE_MODEL,
                    user_id ? user_id : "");
}

// 构造文本问答请求消息。
int axk_protocol_build_text_query(char *buf, size_t buf_size, const char *text) {
    if (!text) return 0;
    return snprintf(buf, buf_size, "%s%s", AXK_RTC_PREFIX_TEXT, text);
}

// 构造 TTS 播放命令消息。
int axk_protocol_build_tts_play(char *buf, size_t buf_size, const char *text) {
    if (!text) return 0;
    return snprintf(buf, buf_size, "%s%s", AXK_RTC_PREFIX_TTS, text);
}

// 构造打断（中断）消息。
int axk_protocol_build_abort(char *buf, size_t buf_size) {
    return snprintf(buf, buf_size, "%s", AXK_RTC_PREFIX_BREAK);
}

// 构造延迟打断消息。
int axk_protocol_build_abort_delay(char *buf, size_t buf_size, int delay_ms) {
    return snprintf(buf, buf_size, "%s%d", AXK_RTC_BREAK_BEGIN, delay_ms);
}

// 构造打断结束消息。
int axk_protocol_build_abort_end(char *buf, size_t buf_size) {
    return snprintf(buf, buf_size, "%s", AXK_RTC_BREAK_END);
}

/* 方式二 cfg 参数 — 完整配置
 * 参考: https://cloud.baidu.com/doc/RTC/s/hm8zjic1q#config中支持参数说明
 * 注意: URL参数模式下参数数量有上限，需逐个验证服务端兼容性
 *
 * 音频基础: audiocodec(opus_cbr_16000), audio_bitrate(32k), aopt(20), dfda(关闭静音填充降延时)
 * 语音识别: ip_to_location(IP转地理), asr_vad(断句200ms), asr_vad_append(粘句),
 *           asr_vad_level(能量阈值45), asr_vad_wait_ms(粘句等待1500ms)
 * TTS播放:  disable_voice_auto_int(关闭自动打断), interruption_words(仅唤醒词可打断),
 *           etbt(TTS文本语音同步), tts_end_delay_ms(结束延迟10ms)
 * 云端3A:  cloud_3A_url(AEC回声消除+ANS降噪+AGC自动增益)
 */

/* 方式二核心配置参数 */
static const char *s_axk_cfg_json =
    "{\"audiocodec\":\"opus_cbr_16000\","
    "\"audio_bitrate\":32000,"
    "\"aopt\":20,"
    "\"dfda\":true,"
    "\"ip_to_location\":true,"
    "\"asr_vad\":300,"
    "\"asr_vad_append\":true,"
    "\"asr_vad_level\":45,"
    "\"asr_vad_wait_ms\":1500,"
#if AXK_UNIFIED_CMD_ENABLE
    /* 统一命令 demo：提高温度类数字与“空调调到”的识别率。 */
    "\"hotwords\":\"二十四度,二十六度,空调调到,温度调到\","
#endif
    "\"disable_voice_auto_int\":true,"
    /* 唤醒词打断由 7014 本地 KWS + [B] 负责；云端 interruption_words 在
     * disable_voice_auto_int=true 下不生效，不再下发，避免误以为云端在管打断。 */
    "\"etbt\":true,"
    "\"tts_end_delay_ms\":10,"
   // "\"audioDebugId\":\"test_0814\","
  //   "\"tts_enable_fast_send\":true,"
 //    "\"tts_fast_send_second\":2,"
 //   "\"tts_fast_send_ratio\":2.0,"
    "\"cloud_3A_url\":{"
    // "\"AEC\":{"
    // "\"enable\":true,"
    // "\"enhanced\":true,"
    // "\"audiobm\":320,"
    // "\"maxEchoDelayMs\":500"
    // "},"
    "\"ANS\":{"
    "\"preMode\":\"M\","
    "\"dfLimitDb\":30"
    "},"
    "\"AGC\":{"
    "\"enable\":true,"
    "\"maxVolume\":70,"
    "\"extraGain\":0"
    "}}}";

// 构造带查询参数的 WebSocket 连接 URL。
int axk_protocol_build_url(const axk_rtc_config_t *cfg, char *url_out, size_t url_size) {
    /* 使用 ws://（非 wss://）：资源受限目标的堆内存无法同时支撑 mbedTLS SSL
     * 与语音器件/WiFi 协议栈，难以获得约 16KB 连续的 SSL 上下文内存。 */
#if AXK_USE_METHOD_2
    /* 方式二：AK/SK 连接 */
    if (cfg->ak[0] == '\0' || cfg->sk[0] == '\0') {
        return -1;
    }

    /* 对 cfg 参数做 URL 编码：原始 JSON 中的冒号会被 URI 解析器误判为 host:port 分隔符 */
    char cfg_encoded[1500];
    int enc_len = url_encode(s_axk_cfg_json, cfg_encoded, sizeof(cfg_encoded));
    if (enc_len < 0) {
        printf("[BAIDU-RTC] ERROR: cfg URL encode failed\r\n");
        return -1;
    }

    int n = snprintf(url_out, url_size,
                     "ws://rtc-aiotgw.exp.bcelive.com/v1/realtime"
                     "?a=%s&ak=%s&sk=%s&ac=opus&cfg=%s&ptime=20",
                     cfg->app_id, cfg->ak, cfg->sk, cfg_encoded);
#else
    /* 方式一：instance_id + token */
    if (cfg->instance_id[0] == '\0' || cfg->token[0] == '\0') {
        return -1;
    }
    int n = snprintf(url_out, url_size,
                     "ws://rtc-aiotgw.exp.bcelive.com/v1/realtime"
                     "?a=%s&id=%s&t=%s&ac=opus&ptime=20",
                     cfg->app_id, cfg->instance_id, cfg->token);
#endif

    if (n < 0 || (size_t)n >= url_size) {
        return -1;
    }
    return n;
}
