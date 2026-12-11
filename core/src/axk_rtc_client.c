/**
 * @file    axk_rtc_client.c
 * @brief   百度 RTC WebSocket 客户端实现。
 * @author  Master-Yang
 * @date    2026-07-21
 * @version 1.0.0
 *
 * 跨平台实现：平台访问经 PAL 抽象层，互斥锁与定时器使用 FreeRTOS 原语。
 */

#include <stdio.h>
#include <string.h>
#include <errno.h>

#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"

#include "cJSON.h"
#include "opus/opus.h"

#include "axk_pal/axk_pal.h"
#include "axk_pal/axk_pal_audio.h"
#include "axk_pal/axk_pal_contract.h"
#include "axk_pal/axk_pal_storage.h"

#include "axk_config.h"
#include "axk_rtc_audio.h"
#include "axk_rtc_client.h"
#include "axk_rtc_protocol.h"
#include "axk_rtc_volume.h"
#include "axk_websocket_client.h"
#include "axk_voice_cmd.h"
#include "axk_sensor_cache.h"
#if defined(BL616CL)
#include "axk_sht30.h"
#endif


/* --- 平台相关外部变量声明（来自 axk_rtc_hw.h）--- */
extern OpusDecoder         *g_axk_opus_decoder;
extern opus_int16          *g_axk_output_buffer;
extern axk_mutex_handle_t  g_axk_decoder_mutex;
extern uint16_t             g_axk_audio_id;
extern uint8_t              g_axk_enable_asr;

/* License 缓存标志（定义于 app/rtc/rtc_main.c）*/
extern bool g_axk_lic_verified;

/*===========================================================================
 * 下行 PCM 环形缓冲区（320B 半帧，无锁）
 *===========================================================================*/

/* 缓冲容量与起播水位：默认值见 core/api/axk_config.h，
 * 可由芯片档案 chips/<chip>/config/axk_resource_cfg.h 覆写 */
static uint8_t  s_axk_pcm_ring[AXK_RING_BUF_SIZE][AXK_VB6824_PCM_CHUNK_SIZE];
static volatile int  s_axk_ring_write = 0;
static volatile int  s_axk_ring_read  = 0;

/* 环形缓冲区写入（仅读取任务调用）*/
// 将数据写入环形缓冲区。
static inline int axk_ring_put(const uint8_t *data) {
    int next = (s_axk_ring_write + 1) % AXK_RING_BUF_SIZE;
    if (next == s_axk_ring_read) {
        return 0;  /* 已满 */
    }
    memcpy(s_axk_pcm_ring[s_axk_ring_write], data, AXK_VB6824_PCM_CHUNK_SIZE);
    s_axk_ring_write = next;
    return 1;
}

/* 环形缓冲区读取（仅播放任务调用）*/
// 从环形缓冲区读取数据。
static inline int axk_ring_get(uint8_t *out) {
    if (s_axk_ring_read == s_axk_ring_write) {
        return 0;  /* 空 */
    }
    memcpy(out, s_axk_pcm_ring[s_axk_ring_read], AXK_VB6824_PCM_CHUNK_SIZE);
    s_axk_ring_read = (s_axk_ring_read + 1) % AXK_RING_BUF_SIZE;
    return 1;
}

// 获取环形缓冲区中的数据项数量。
static inline int axk_ring_count(void) {
    if (s_axk_ring_write >= s_axk_ring_read) {
        return s_axk_ring_write - s_axk_ring_read;
    }
    return AXK_RING_BUF_SIZE - s_axk_ring_read + s_axk_ring_write;
}

// 将环形缓冲区复位为空。
static inline void axk_ring_flush(void) {
    s_axk_ring_read = s_axk_ring_write;
}

#define MUSIC_PENDING_TIMEOUT_MS 500    /* music_pending 且 ring 低水位持续无数据时的强制切换超时(ms) */

static bool            s_axk_play_running = false;
static volatile bool   s_axk_flush_requested = false;
static volatile bool   s_axk_tts_active = false;       /* TTS 播放激活标志，用于静音填充 */
static volatile bool   s_axk_tts_end_pending = false;  /* 已收到 TTS_END 但环形缓冲未排空，延迟清除 s_axk_tts_active */
static volatile bool   s_axk_music_pending = false;  /* 导读在播时音乐待播放, 等导读播完再切 */
static volatile bool   s_axk_tts_prebuf_high = false;  /* TTS 期间提高起播水位的标志 */
static volatile bool   s_axk_tts_server_received = false; /* 服务端 TTS 已到达标志，用于智能延迟互斥 */
static volatile bool   s_axk_interrupt_pending = false;  /* 打断后等待新的 TTS，丢弃残留帧 */
static volatile bool   s_axk_discard_tts = false;        /* 退出后丢弃所有后续 TTS BIN 帧 */
static volatile bool   s_axk_music_active = false;  /* 云端音乐流激活中——上行保持关闭直至收到 END */
static volatile bool   s_axk_music_announced = false;  /* 已收到云播放资源信息，音乐即将开始——门控上行 */

static axk_timer_handle_t  s_axk_tts_delay_timer = NULL;    /* TTS 延迟发送定时器（1500ms）*/
static char            s_axk_tts_delay_text[64] = {0};  /* 延迟 TTS 文本缓存 */
static uint32_t        s_axk_silence_streak = 0; /* 连续静音填充的半帧数（欠载恢复）*/
static uint32_t        s_axk_play_underrun_count = 0; /* 播放欠载累计次数（数据未播完即断流）*/
static uint32_t        s_axk_play_lowwater_count = 0; /* 低水位主动暂停累计次数 */
static uint32_t        s_axk_uplink_drop_count = 0;   /* 上行丢帧累计次数（锁忙或写出失败）*/

/*===========================================================================
 * 连接状态
 *===========================================================================*/

static axk_websocket_client_t s_axk_ws_client;
static axk_ws_subprotocol_t *s_axk_subprotocol = NULL;
static axk_rtc_config_t s_axk_config;
static axk_rtc_state_t s_axk_state = AXK_RTC_STATE_DISCONNECTED;
static axk_rtc_event_callbacks_t s_axk_callbacks;
static axk_rtc_fc_handler_t s_axk_fc_handler = NULL;
static bool s_axk_sending_audio = false;
/* 退出流程锁：阻止 TTS_END/IDLE/超时兜底在会话退出后重新打开麦克风。 */
static bool s_axk_uplink_suppressed = false;
static char s_axk_mac_str[18];
static bool s_axk_initialized = false;
static bool s_axk_is_production_server = false;
static axk_mutex_handle_t s_axk_ws_mutex = NULL;   /* WebSocket 读写互斥锁 */

/* WebSocket 回调函数声明 */
static void axk_client_onopen_static(void *websocket);
static void axk_client_onmessage_static(void *websocket, axk_ws_message_t *message);
static void axk_client_onclose_static(void *websocket, int code, const char *message);
static void axk_client_onerror_static(void *websocket, const char *message);

/*===========================================================================
 * TTS 智能延迟定时器回调
 * 1500ms 后：若服务端 TTS 未到达且会话仍处于活动状态，则发送本地 TTS。
 *===========================================================================*/

// TTS 延迟定时器回调，发送缓存的文本。
static void axk_client_tts_delay_timer_cb(axk_timer_handle_t xTimer) {
    (void)xTimer;
    /* 服务端 TTS 已到达 → 跳过本地 TTS */
    if (s_axk_tts_server_received) {
        printf("[TTS-DELAY] server TTS received, skip local\r\n");
        return;
    }
    /* 会话被打断（用户再次说话）→ 跳过 */
    if (s_axk_state != AXK_RTC_STATE_READY) {
        printf("[TTS-DELAY] session not ready, skip\r\n");
        return;
    }
    /* 发送本地 TTS */
    if (s_axk_tts_delay_text[0] && s_axk_ws_mutex) {
        if (axk_mutex_lock(s_axk_ws_mutex, 0) == -1) {
            return;
        }
        axk_websocket_client_write_data(&s_axk_ws_client,
            s_axk_tts_delay_text, strlen(s_axk_tts_delay_text), AXK_WS_OP_TEXT);
        axk_mutex_unlock(s_axk_ws_mutex);
        printf("[TTS-DELAY] sent local TTS: %s\r\n", s_axk_tts_delay_text);
    }
}

/*===========================================================================
 * 内部辅助函数
 *===========================================================================*/

// 更新客户端状态并通知回调。
static void axk_client_set_state_internal(axk_rtc_state_t new_state) {
    if (s_axk_state == new_state) {
        return;
    }
    s_axk_state = new_state;
    printf("[BAIDU-RTC] state -> %d\r\n", (int)new_state);
    if (s_axk_callbacks.on_state_change) {
        s_axk_callbacks.on_state_change(new_state);
    }
}

// 向应用回调通知错误。
static void axk_client_notify_error(const char *msg) {
    printf("[BAIDU-RTC] ERROR: %s\r\n", msg);
    if (s_axk_callbacks.on_error) {
        s_axk_callbacks.on_error(msg);
    }
}

/*===========================================================================
 * 客户端初始化/反初始化
 *===========================================================================*/

// 检查客户端是否已初始化（互斥锁/WS 状态有效）。
bool axk_client_is_initialized(void) {
    return s_axk_initialized;
}

// 检查云端音乐当前是否正在播放。
bool axk_client_is_music_active(void) {
    return s_axk_music_active;
}

// 检查音乐切换是否处于待定状态（导读 TTS 未播完，音乐已延迟）。
bool axk_client_is_music_pending(void) {
    return s_axk_music_pending;
}

// 检查云端音乐是否已宣告（已收到 PLAY_AUDIO，即将开始）。
bool axk_client_is_music_announced(void) {
    return s_axk_music_announced;
}

// 初始化 RTC 客户端，创建解码器和缓冲区。
int axk_client_init(void) {
    if (s_axk_initialized) {
        return 0;
    }

    /* 将环形缓冲区初始化为空 */
    s_axk_ring_write = 0;
    s_axk_ring_read  = 0;

    /* 创建子协议回调结构体 */
    s_axk_subprotocol = (axk_ws_subprotocol_t *)malloc(sizeof(axk_ws_subprotocol_t));
    if (!s_axk_subprotocol) {
        printf("[BAIDU-RTC] Failed to alloc subprotocol\r\n");
        return -2;
    }
    memset(s_axk_subprotocol, 0, sizeof(axk_ws_subprotocol_t));
    s_axk_subprotocol->name = "baidu-rtc";
    s_axk_subprotocol->onopen = axk_client_onopen_static;
    s_axk_subprotocol->onmessage = axk_client_onmessage_static;
    s_axk_subprotocol->onclose = axk_client_onclose_static;
    s_axk_subprotocol->onerror = axk_client_onerror_static;

    /* 初始化 WebSocket 客户端 */
    axk_websocket_client_init(&s_axk_ws_client, NULL, 0);

    /* 创建 WS 写互斥锁 */
    if (axk_mutex_create(&s_axk_ws_mutex) != 0) {
        printf("[BAIDU-RTC] Failed to create ws mutex\r\n");
        return -3;
    }

    /* 创建 TTS 智能延迟定时器（1500ms，单次触发）*/
    if (axk_timer_create(&s_axk_tts_delay_timer, "tts_dly",
        1500, 0, axk_client_tts_delay_timer_cb) != 0) {
        printf("[BAIDU-RTC] Failed to create TTS delay timer\r\n");
        return -4;
    }

    s_axk_initialized = true;
    printf("[BAIDU-RTC] client init OK, free heap=%lu\r\n",
              (unsigned long)axk_task_get_free_heap());
    return 0;
}

// 反初始化 RTC 客户端并释放资源。
void axk_client_deinit(void) {
    s_axk_is_production_server = false;
    s_axk_initialized = false;
    s_axk_sending_audio = false;

    /* 先停止播放任务 */
    s_axk_play_running = false;
    axk_ring_flush();
    s_axk_tts_active = false;
    s_axk_tts_end_pending = false;
    s_axk_music_active = false;
    s_axk_music_pending = false;  /* 重连后残留会导致全量 BINARY 丢弃, deinit 一并清掉 */
    s_axk_music_announced = false;  /* 预告是会话内状态, 跨会话必须清零 */

    /* 停止并删除 TTS 延迟定时器 */
    if (s_axk_tts_delay_timer) {
        axk_timer_stop(s_axk_tts_delay_timer);
        axk_timer_delete(s_axk_tts_delay_timer);
        s_axk_tts_delay_timer = NULL;
    }
    s_axk_tts_server_received = false;

    if (s_axk_subprotocol) {
        free(s_axk_subprotocol);
        s_axk_subprotocol = NULL;
    }

    /* 释放 WS 互斥锁 */
    if (s_axk_ws_mutex) {
        axk_mutex_delete(s_axk_ws_mutex);
        s_axk_ws_mutex = NULL;
    }

    /* 清除 WS 客户端状态，防止重连时悬垂指针导致 UAF */
    memset(&s_axk_ws_client, 0, sizeof(s_axk_ws_client));

    printf("[BAIDU-RTC] client deinit\r\n");
}

/*===========================================================================
 * 连接管理
 *===========================================================================*/

// 通过 WebSocket 连接百度 RTC 服务器。
int axk_client_connect(const axk_rtc_config_t *cfg, const char *mac) {
    if (!s_axk_initialized) {
        return -1;
    }

    /* 保存配置 */
    memcpy(&s_axk_config, cfg, sizeof(s_axk_config));
    if (mac) {
        strncpy(s_axk_mac_str, mac, sizeof(s_axk_mac_str) - 1);
        s_axk_mac_str[sizeof(s_axk_mac_str) - 1] = '\0';
    }

    /* 构建 URL */
    char url[1500];
    {
        int url_len = axk_protocol_build_url(cfg, url, sizeof(url));

        if (url_len < 0) {
            /* 参数缺失或缓冲不足：继续用未初始化/截断的 URI 只会在 WS 层
             * 报一个无信息的 -3，这里明确返回，便于区分参数问题与网络问题 */
            printf("[BAIDU-RTC] build url failed (check appid/ak/sk)\r\n");
            axk_client_set_state_internal(AXK_RTC_STATE_ERROR);
            return -4;
        }
    }

    /* 通过 URL 判断是否为生产服务器 */
    s_axk_is_production_server = (strstr(url, "rtc-aiotgw.exp.bcelive.com") != NULL);
    strncpy(s_axk_config.server_url, url, sizeof(s_axk_config.server_url) - 1);

    axk_client_set_state_internal(AXK_RTC_STATE_CONNECTING);

    /* SSL：仅对 wss:// 启用 */
#if USE_WSS_URL
    if (strncmp(url, "wss://", 6) == 0) {
        int ssl_ret = axk_websocket_client_ssl_init(&s_axk_ws_client, NULL, NULL, NULL, NULL);
        if (ssl_ret != 0) {
            axk_client_notify_error("SSL init failed");
            axk_client_set_state_internal(AXK_RTC_STATE_ERROR);
            return -2;
        }
        s_axk_ws_client.flags |= WEBSOCKET_FLAG_SSL;
    }
#endif

    /* 设置子协议和 URI */
    s_axk_ws_client.subprotocol = s_axk_subprotocol;
    s_axk_ws_client.uri = s_axk_config.server_url;

    /* 发起连接 */
    if (axk_websocket_client_connect(&s_axk_ws_client) == -1) {
        axk_client_notify_error("connect failed");
        axk_client_set_state_internal(AXK_RTC_STATE_ERROR);
        return -3;
    }

    printf("[BAIDU-RTC] connected, waiting for license...\r\n");
    return 0;
}

// 通知播放任务退出其主循环（用于会话级清理）。
void axk_client_stop_play(void) {
    s_axk_play_running = false;
    s_axk_flush_requested = true;
    s_axk_interrupt_pending = false;
}

// 播放任务是否仍在运行：会话退出尾等它收尾时以本标志为准
// （任务句柄只由会话任务在退出路径上清空，盯句柄会必然空等满超时）。
bool axk_client_play_is_running(void) {
    return s_axk_play_running;
}

// 断开与服务器的连接并清理状态。
void axk_client_disconnect(void) {
    s_axk_sending_audio = false;
    s_axk_play_running = false;
    s_axk_flush_requested = true;
    s_axk_interrupt_pending = false;  /* 清除打断门控 */
    s_axk_music_announced = false;    /* 连接已断, 预告状态不得跨会话残留 */

    /* 安全关闭 fd。
     *
     * 调用方在调用本函数前必须完成以下步骤：
     *   1. 设置 g_axk_connected = false
     *   2. 调用 shutdown(fd, SHUT_RD) 唤醒 axk_read 的 read()
     *   3. 等待 axk_read 退出
     *
     * 本函数仅关闭 fd 并复位状态。
     * 使用 >= 0 判断：axk_websocket_client_close() 已将 fd 置为 -1，避免重复关闭；
     * 描述符 0 是合法连接，不能以 0 作为"无连接"标记。
     */
    if (s_axk_ws_client.fd >= 0) {
        close(s_axk_ws_client.fd);
    }
    s_axk_ws_client.fd = -1;
    s_axk_ws_client.state = 0;
    axk_client_set_state_internal(AXK_RTC_STATE_DISCONNECTED);
}

/*===========================================================================
 * WebSocket 回调
 *===========================================================================*/

// WebSocket open 回调。
/**
 * @brief 从 [F] 的 parameter_list（对象或数组）中取字符串参数。
 */
static const char *axk_fc_param_string(const cJSON *params, const char *key)
{
    if (params == NULL) {
        return NULL;
    }

    if (params->type == cJSON_Object) {
        cJSON *v = cJSON_GetObjectItem((cJSON *)params, key);
        return (v != NULL && v->valuestring != NULL) ? v->valuestring : NULL;
    }

    if (params->type == cJSON_Array) {
        const cJSON *item;

        for (item = params->child; item != NULL; item = item->next) {
            if (item->child != NULL && item->child->string != NULL &&
                strcmp(item->child->string, key) == 0 &&
                item->child->valuestring != NULL) {
                return item->child->valuestring;
            }

            /* 兼容 [{"key":"device","value":"fan"}] / [{"name":...}] */
            if (item->child != NULL && item->child->string != NULL &&
                item->child->valuestring != NULL &&
                (strcmp(item->child->string, "key") == 0 ||
                 strcmp(item->child->string, "name") == 0) &&
                strcmp(item->child->valuestring, key) == 0) {
                cJSON *v = cJSON_GetObjectItem((cJSON *)item, "value");
                return (v != NULL && v->valuestring != NULL) ? v->valuestring : NULL;
            }
        }
    }

    return NULL;
}

/**
 * @brief 在线 [F] 动作在本机路径下的补发入口。
 *
 * 预编译的统一命令层在 MCP 路径会发 mcp_set；在本地路径只更新状态和回执，
 * 不会驱动灯链。这里在回调前补发一次统一动作，让 M64 本地灯链和 CH32
 * 屏幕都能收到；MCP 路径下通用设备交给命令层，避免重复。
 */
static void axk_fc_publish_local(const char *json, size_t len)
{
    static const char *const tools[] = {
        "light", "fan", "curtain", "door_lock",
        "tv", "robot_vacuum", "socket", "toilet"
    };
    cJSON *root;
    cJSON *inner = NULL;
    cJSON *fn = NULL;
    cJSON *params = NULL;
    const char *tool = NULL;
    const char *action = NULL;
    uint8_t cmd_id = 0;
    uint8_t is_light = 0;
    uint8_t supported = 0;
    uint8_t i;

    (void)len;

    root = cJSON_Parse(json);
    if (root == NULL) {
        return;
    }

    fn = cJSON_GetObjectItem(root, "function_name");
    params = cJSON_GetObjectItem(root, "parameter_list");
    if (params == NULL) {
        params = cJSON_GetObjectItem(root, "arguments");
    }

    if (fn == NULL) {
        cJSON *content = cJSON_GetObjectItem(root, "content");

        if (content != NULL && content->valuestring != NULL) {
            inner = cJSON_Parse(content->valuestring);
            if (inner != NULL) {
                fn = cJSON_GetObjectItem(inner, "function_name");
                if (params == NULL) {
                    params = cJSON_GetObjectItem(inner, "parameter_list");
                }
                if (params == NULL) {
                    params = cJSON_GetObjectItem(inner, "arguments");
                }
            }
        }
    }

    if (fn != NULL && fn->valuestring != NULL) {
        if (strcmp(fn->valuestring, "turn_on_light") == 0) {
            tool = "light";
            action = "on";
            cmd_id = 2;
            is_light = 1;
        } else if (strcmp(fn->valuestring, "turn_off_light") == 0) {
            tool = "light";
            action = "off";
            cmd_id = 3;
            is_light = 1;
        }
    }

    if (tool == NULL) {
        tool = axk_fc_param_string(params, "device");
        action = axk_fc_param_string(params, "action");
    }

    if (tool != NULL && action != NULL) {
        for (i = 0; i < sizeof(tools) / sizeof(tools[0]); i++) {
            if (strcmp(tool, tools[i]) == 0) {
                supported = 1;
                break;
            }
        }

        /* 灯在两种路径下都要补发（原在线灯分支没有动作通道）；
         * 其他设备只在本地路径补发，MCP 路径由命令层发 mcp_set。 */
        if (supported && (is_light || axk_voice_path_get() == AXK_VOICE_PATH_LOCAL)) {
            axk_voice_cmd_publish_mcp(tool, action, cmd_id, false, 0);
            printf("[BAIDU-RTC] [F]: local publish %s/%s\r\n", tool, action);
        }
    }

    if (inner != NULL) {
        cJSON_Delete(inner);
    }
    cJSON_Delete(root);
}

/**
 * @brief 取当前温湿度：本地路径读 M64 的 SHT30，MCP 路径用 CH32 缓存。
 */
static int axk_client_get_sht30(int16_t *temp_x10, uint16_t *rh_x10)
{
#if defined(BL616CL)
    if (axk_voice_path_get() == AXK_VOICE_PATH_LOCAL) {
        float t;
        float h;

        if (axk_sht30_read(&t, &h) != 0) {
            return 0;
        }

        *temp_x10 = (int16_t)((t >= 0.0f) ? (t * 10.0f + 0.5f)
                                          : (t * 10.0f - 0.5f));
        *rh_x10 = (uint16_t)(h * 10.0f + 0.5f);
        return 1;
    }

    return axk_sensor_cache_get(temp_x10, rh_x10);
#else
    (void)temp_x10;
    (void)rh_x10;
    return 0;
#endif
}

/**
 * @brief 处理在线 Function Call get_sht30，立即回 TTS 和 [F]: 结果。
 *
 * @return 1 = 是 get_sht30 并已处理；0 = 其他功能
 */
static int axk_client_try_reply_sht30(const char *json, size_t len)
{
    cJSON *root;
    cJSON *inner = NULL;
    cJSON *fn = NULL;
    cJSON *sid_json;
    char sid[40] = {0};
    char tstr[16];
    char hstr[16];
    char tts[96];
    char result[192];
    int16_t temp_x10 = 0;
    uint16_t rh_x10 = 0;
    int ok;
    int t_abs;

    (void)len;

    root = cJSON_Parse(json);
    if (root == NULL) {
        return 0;
    }

    sid_json = cJSON_GetObjectItem(root, "session_id");
    if (sid_json != NULL && sid_json->valuestring != NULL) {
        strncpy(sid, sid_json->valuestring, sizeof(sid) - 1);
    }

    fn = cJSON_GetObjectItem(root, "function_name");
    if (fn == NULL) {
        cJSON *content = cJSON_GetObjectItem(root, "content");

        if (content != NULL && content->valuestring != NULL) {
            inner = cJSON_Parse(content->valuestring);
            if (inner != NULL) {
                fn = cJSON_GetObjectItem(inner, "function_name");
            }
        }
    }

    if (fn == NULL || fn->valuestring == NULL ||
        strcmp(fn->valuestring, "get_sht30") != 0) {
        if (inner != NULL) {
            cJSON_Delete(inner);
        }
        cJSON_Delete(root);
        return 0;
    }

    ok = axk_client_get_sht30(&temp_x10, &rh_x10);
    if (ok) {
        t_abs = (temp_x10 < 0) ? -temp_x10 : temp_x10;
        snprintf(tstr, sizeof(tstr), "%s%d.%d", (temp_x10 < 0) ? "-" : "",
                 t_abs / 10, t_abs % 10);
        snprintf(hstr, sizeof(hstr), "%d.%d", rh_x10 / 10, rh_x10 % 10);
        snprintf(tts, sizeof(tts), "[TTS]:当前温度%s度，湿度%s%%", tstr, hstr);
        snprintf(result, sizeof(result),
                 "[F]:{\"session_id\":\"%s\",\"result\":\"ok\","
                 "\"message\":\"当前温度%s度，湿度%s%%\"}",
                 sid, tstr, hstr);
    } else {
        snprintf(tts, sizeof(tts), "[TTS]:温湿度数据暂时不可用");
        snprintf(result, sizeof(result),
                 "[F]:{\"session_id\":\"%s\",\"result\":\"error\","
                 "\"message\":\"温湿度数据暂时不可用\"}", sid);
    }

    (void)axk_client_ws_write_try(tts, strlen(tts), false);
    (void)axk_client_ws_write_try(result, strlen(result), false);
    printf("[BAIDU-RTC] [F]: get_sht30 ok=%d t=%d rh=%d\r\n",
           ok, (int)temp_x10, (int)rh_x10);

    if (inner != NULL) {
        cJSON_Delete(inner);
    }
    cJSON_Delete(root);
    return 1;
}

static void axk_client_onopen_static(void *websocket) {
    axk_websocket_client_t *client = (axk_websocket_client_t *)websocket;
    printf("[BAIDU-RTC] WS open, fd=%d\r\n", client->fd);

    /* 不立即进入 READY——等待 [MEDIA]:[READY] 服务端初始化完成，再发送 DEVICE_INFO。
     * READY 状态仅由 [LIC]:[RES]:[PASS]（生产环境）或 AGENTID（测试环境）触发。 */
    axk_client_set_state_internal(AXK_RTC_STATE_LICENSING);
}

// WebSocket message 回调。
static void axk_client_onmessage_static(void *websocket, axk_ws_message_t *message) {
    static axk_rtc_message_t msg;  /* static：节省栈空间，放入 BSS 段 */

    switch (message->opcode) {
    case AXK_WS_OP_TEXT: {
        /* 确保以空字符结尾 */
        char *text = (char *)message->payload;
        size_t text_len = message->payload_len;

        /* 服务端 TEXT 帧带有 2 字节前缀（00 XX / 01 XX），匹配前先去除 */
        if (text_len >= 2 && (text[0] == 0x00 || text[0] == 0x01)) {
            printf("[BAIDU-RTC] stripping 2B prefix %02x %02x\r\n",
                   (unsigned char)text[0], (unsigned char)text[1]);
            text += 2;
            text_len -= 2;
        }

        axk_rtc_msg_type_t type = axk_protocol_parse_text(text, text_len, &msg);

        switch (type) {
        case AXK_RTC_MSG_EVENT:
            switch (msg.event) {
            case AXK_EVT_LIC_MUST:
                /* License 质询 → 以激活消息响应 */
                printf("[BAIDU-RTC] License challenge received, sending active...\r\n");
                {
                    static char lic_buf[256];  /* static：节省栈空间 */
                    int lic_len = axk_protocol_build_license_active(lic_buf, sizeof(lic_buf),
                                                                  s_axk_mac_str, s_axk_mac_str,
                                                                  s_axk_config.license_key);
                    if (AXK_MUTEX_TRY_OR_SKIP(s_axk_ws_mutex, 1000)) {
                        axk_websocket_client_write_data(&s_axk_ws_client, lic_buf, lic_len, AXK_WS_OP_TEXT);
                        axk_mutex_unlock(s_axk_ws_mutex);
                        printf("[BAIDU-RTC] sent license active\r\n");
                    } else {
                        /* 拿不到写互斥量就跳过本次上行，**绝不能**在未持锁时解锁：
                         * 那会释放别人的锁，触发 FreeRTOS 优先级继承断言（pxTCB == pxCurrentTCB）
                         * 并复位设备。 */
                        printf("[BAIDU-RTC] ws busy, license active skipped\r\n");
                    }
                }
                break;

            case AXK_EVT_LIC_RES_PASS:
                printf("[BAIDU-RTC] License PASSED!\r\n");
                axk_client_set_state_internal(AXK_RTC_STATE_READY);
                {
                    /* License PASS 后才是真正的 READY：每次连接都在此下发会话级
                     * 配置，避免早于 READY 被服务端忽略，也覆盖重连场景。 */
                    static const char *const setup_cmds[] = {
                        "[SET]:[AUTO_INT]:[FALSE]",
                        "[SET]:[RESET]:{\"context\":true}",
                    };
                    size_t ci;

                    for (ci = 0; ci < sizeof(setup_cmds) / sizeof(setup_cmds[0]); ci++) {
                        if (AXK_MUTEX_TRY_OR_SKIP(s_axk_ws_mutex, 1000)) {
                            axk_websocket_client_write_data(&s_axk_ws_client,
                                                            setup_cmds[ci],
                                                            strlen(setup_cmds[ci]),
                                                            AXK_WS_OP_TEXT);
                            axk_mutex_unlock(s_axk_ws_mutex);
                            printf("[BAIDU-RTC] sent %s\r\n", setup_cmds[ci]);
                        } else {
                            printf("[BAIDU-RTC] ws busy, %s skipped\r\n", setup_cmds[ci]);
                        }
                    }
                }
                if (s_axk_callbacks.on_license_result) { s_axk_callbacks.on_license_result(true); }
                break;

            case AXK_EVT_LIC_RES_FAILED:
                printf("[BAIDU-RTC] License FAILED!\r\n");
                if (s_axk_callbacks.on_license_result) { s_axk_callbacks.on_license_result(false); }
                axk_client_set_state_internal(AXK_RTC_STATE_ERROR);
                break;

            case AXK_EVT_MEDIA_READY:
                printf("[BAIDU-RTC] Media ready\r\n");
                {
                    /* 服务端初始化完成，发送设备信息 */
                    static char buf[256];
                    int len = axk_protocol_build_device_info(buf, sizeof(buf), s_axk_mac_str);
                    if (AXK_MUTEX_TRY_OR_SKIP(s_axk_ws_mutex, 1000)) {
                        axk_websocket_client_write_data(&s_axk_ws_client, buf, len, AXK_WS_OP_TEXT);
                        axk_mutex_unlock(s_axk_ws_mutex);
                        printf("[BAIDU-RTC] sent device info: %s\r\n", buf);
                    } else {
                        /* 同 LIC_MUST：拿不到锁就跳过，不可误释放 */
                        printf("[BAIDU-RTC] ws busy, device info skipped\r\n");
                    }
                }
                /* 始终等待服务器对本连接的 License 校验结果：
                 * 本地缓存（brtc_lic_ok）仅表示设备激活过，服务器每次连接
                 * 仍会独立发起 MUST→PASS 校验。若在此跳过等待直接置 READY，
                 * 会造成 BRTC_READY 早于服务器 PASS 发布，状态与真实可用性
                 * 不一致。READY 仅由 [LIC]:[RES]:[PASS] 触发。 */
                axk_client_set_state_internal(AXK_RTC_STATE_LICENSING);
                break;

            case AXK_EVT_VOICE_COMING:
                if (s_axk_discard_tts) {
                    printf("[BAIDU-RTC] Voice coming ignored (discarding)\r\n");
                    break;
                }
                /* TTS 播放期间：服务端 VAD 可能因回声误触发，不要打断 */
                if (s_axk_tts_active) {
                    printf("[BAIDU-RTC] Voice coming ignored (TTS active)\r\n");
                    if (s_axk_callbacks.on_dialog_state) {
                        s_axk_callbacks.on_dialog_state(AXK_RTC_DIALOG_LISTENING);
                    }
                    break;
                }
                /* 环形缓冲为空时跳过 flush（空操作，避免重复的 flush 日志）*/
                if (axk_ring_count() == 0) {
                    if (s_axk_callbacks.on_dialog_state) {
                        s_axk_callbacks.on_dialog_state(AXK_RTC_DIALOG_LISTENING);
                    }
                    break;
                }
                printf("[BAIDU-RTC] Voice coming (interrupt)\r\n");
                axk_client_flush_audio();
                /* 取消 TTS 延迟定时器（用户再次说话）*/
                s_axk_tts_server_received = true;
                if (s_axk_tts_delay_timer) {
                    axk_timer_stop(s_axk_tts_delay_timer);
                }
                if (s_axk_callbacks.on_dialog_state) {
                    s_axk_callbacks.on_dialog_state(AXK_RTC_DIALOG_LISTENING);
                }
                break;

            case AXK_EVT_VOICE_DISAPPEAR:
                printf("[BAIDU-RTC] Voice disappear\r\n");
                break;

            case AXK_EVT_TTS_BEGIN:
                if (s_axk_discard_tts) {
                    printf("[BAIDU-RTC] TTS begin ignored (discarding)\r\n");
                    break;
                }
                printf("[BAIDU-RTC] TTS begin\r\n");
                s_axk_tts_active = true;
                axk_client_set_sending_audio(false);  /* TTS 期间禁用上行，防止回声 */
                if (g_axk_opus_decoder) {
                    if (g_axk_decoder_mutex) xSemaphoreTake(g_axk_decoder_mutex, portMAX_DELAY);
                    opus_decoder_ctl(g_axk_opus_decoder, OPUS_RESET_STATE);
                    if (g_axk_decoder_mutex) xSemaphoreGive(g_axk_decoder_mutex);
                }
                s_axk_tts_end_pending = false;  /* 新 TTS 开始，清除待定标志 */
                s_axk_interrupt_pending = false; /* 新 TTS 已到达，允许播放 */
                s_axk_tts_prebuf_high = true;  /* TTS 开始，提高起播水位 */
                /* 智能延迟：服务端 TTS 已到达，取消本地延迟定时器 */
                s_axk_tts_server_received = true;
                if (s_axk_tts_delay_timer) {
                    axk_timer_stop(s_axk_tts_delay_timer);
                }

                if (s_axk_callbacks.on_dialog_state) {
                    s_axk_callbacks.on_dialog_state(AXK_RTC_DIALOG_SPEAKING);
                }
                break;

            case AXK_EVT_TTS_END:
                printf("[BAIDU-RTC] TTS end\r\n");
                /* 卡顿量化：累计欠载与低水位暂停次数；同一段回复前后对比增长量。 */
                printf("[AUDIO] play stats: underrun=%u lowwater=%u\r\n",
                       (unsigned)s_axk_play_underrun_count,
                       (unsigned)s_axk_play_lowwater_count);
                s_axk_tts_end_pending = true;  /* 延迟清除，等待环形缓冲排空后再清除 s_axk_tts_active */
                s_axk_tts_prebuf_high = false;  /* TTS 结束，起播水位回到停顿表 */
                if (!s_axk_music_active && !s_axk_music_pending && !s_axk_music_announced) {
                    axk_client_set_sending_audio(true);  /* TTS 结束，重新启用上行（音乐激活/待定/已宣告时跳过）*/
                }
                if (s_axk_callbacks.on_dialog_state) {
                    s_axk_callbacks.on_dialog_state(AXK_RTC_DIALOG_IDLE);
                }
                break;

            case AXK_EVT_PLAY_AUDIO_CONTENT:
                /* 云播放资源信息：收到即视为音乐预告，立即关闭上行。
                 * 官方事件表：云播放下发 PLAY_AUDIO_CONTENT；PLAY_AUDIO 只用于端播放 URL。 */
                if (s_axk_discard_tts || s_axk_interrupt_pending) {
                    printf("[BAIDU-RTC] Music announce ignored (discarding/interrupt)\r\n");
                    break;
                }
                if (s_axk_music_active) {
                    break;  /* 下一首预告：音乐期上行已关闭，无需重复处理 */
                }
                s_axk_music_announced = true;
                if (axk_client_is_sending_audio()) {
                    axk_client_set_sending_audio(false);
                }
                printf("[BAIDU-RTC] Music announced, uplink closed until begin/end\r\n");
                break;

            case AXK_EVT_PLAY_AUDIO: {
                /* 日志只保留地址主体：查询串和片段可能带签名参数，完整打印
                 * 会让日志读者拿到可复用的临时播放凭证。 */
                const char *url = msg.text ? msg.text : "";
                int url_len = (int)msg.text_len;
                const char *cut = NULL;

                if (msg.text_len > 0) {
                    const char *query = memchr(url, '?', msg.text_len);
                    const char *fragment = memchr(url, '#', msg.text_len);
                    cut = query;
                    if (fragment != NULL && (cut == NULL || fragment < cut)) {
                        cut = fragment;
                    }
                    if (cut != NULL) {
                        url_len = (int)(cut - url);
                    }
                }
                printf("[BAIDU-RTC] Remote audio URL: %.*s%s\r\n",
                       url_len, url, cut ? "?<redacted>" : "");
                s_axk_music_announced = true;  /* 端播放资源已确认，即将开始 */
                /* 仅记录 URL，不发送 TTS，避免打断服务端播放 */
                break;
            }

            case AXK_EVT_REMOTE_PLAYER_BEGIN:
                printf("[BAIDU-RTC] Remote player begin — cloud music stream\r\n");
                s_axk_music_announced = false;  /* 已收到 begin，宣告已消费 */
                /* 打断后音乐流恢复（如"继续播放"无 TTS 导语）——清除打断门控与残留：
                 * interrupt_pending 只能被 TTS_BEGIN 清除, 无 TTS 时 play_task 卡死丢帧;
                 * tts_end_pending 被打断后的 REMOTE_PLAYER_END 无条件置位污染, 致 begin 误 defer */
                if (s_axk_interrupt_pending) {
                    s_axk_interrupt_pending = false;
                    s_axk_tts_end_pending = false;
                }
                /* 语音仍在播放或缓冲未排空时延迟切歌，避免音乐接管截断语音尾部 */
                if (s_axk_tts_active || s_axk_tts_end_pending) {
                    printf("[BAIDU-RTC] TTS still active, defer music switch\r\n");
                    s_axk_music_pending = true;
                    axk_client_set_sending_audio(false);
                    if (s_axk_callbacks.on_dialog_state) {
                        s_axk_callbacks.on_dialog_state(AXK_RTC_DIALOG_SPEAKING);
                    }
                    break;
                }
                /* 云端音乐 Opus 参数可能与 TTS 不同，复位解码器以避免崩溃 */
                if (g_axk_opus_decoder) {
                    if (g_axk_decoder_mutex) xSemaphoreTake(g_axk_decoder_mutex, portMAX_DELAY);
                    opus_decoder_ctl(g_axk_opus_decoder, OPUS_RESET_STATE);
                    if (g_axk_decoder_mutex) xSemaphoreGive(g_axk_decoder_mutex);
                }
                /* 音乐播放期间禁用上行——仅允许唤醒词打断 */
                axk_client_set_sending_audio(false);
                s_axk_music_active = true;
                s_axk_tts_active = true;
                s_axk_interrupt_pending = false;
                s_axk_tts_prebuf_high = true;
                if (s_axk_callbacks.on_dialog_state) {
                    s_axk_callbacks.on_dialog_state(AXK_RTC_DIALOG_SPEAKING);
                }
                break;

            case AXK_EVT_REMOTE_PLAYER_END:
                printf("[BAIDU-RTC] Remote player end\r\n");
                /* 清除音乐流遗留的解码器状态（参数可能与 TTS 不同）*/
                if (g_axk_opus_decoder) {
                    if (g_axk_decoder_mutex) xSemaphoreTake(g_axk_decoder_mutex, portMAX_DELAY);
                    opus_decoder_ctl(g_axk_opus_decoder, OPUS_RESET_STATE);
                    if (g_axk_decoder_mutex) xSemaphoreGive(g_axk_decoder_mutex);
                }
                s_axk_tts_end_pending = true;
                s_axk_tts_prebuf_high = false;
                /* 发送 [B]:[END] 以恢复服务端 ASR 监听状态 */
                {
                    char end_buf[16];
                    int end_len = axk_protocol_build_abort_end(end_buf, sizeof(end_buf));
                    (void)axk_client_ws_write_try(end_buf, end_len, false);
                    printf("[BAIDU-RTC] Sent [B]:[END] to resume ASR after cloud story\r\n");
                }
                /* 音乐结束后重新启用上行（唤醒词打断模式） */
                /* 结束指令在待切换期间到达：清 pending 残留，避免状态错乱 */
                s_axk_music_pending = false;
                s_axk_music_active = false;
                s_axk_music_announced = false;  /* 音乐已结束 */
                axk_client_set_sending_audio(true);
                if (s_axk_callbacks.on_dialog_state) {
                    s_axk_callbacks.on_dialog_state(AXK_RTC_DIALOG_IDLE);
                }
                break;

            case AXK_EVT_CONID:
                printf("[BAIDU-RTC] Session ID: %.*s\r\n", (int)msg.text_len, msg.text);
                break;

            case AXK_EVT_AGENTID:
                printf("[BAIDU-RTC] Agent ID: %.*s\r\n", (int)msg.text_len, msg.text);
                /* 测试服务器（无 License）：收到 AGENTID 表示就绪
                 * 生产服务器：等待 [LIC]:[RES]:[PASS]，AGENTID 为无效操作 */
                if (s_axk_state == AXK_RTC_STATE_LICENSING && !s_axk_is_production_server) {
                    axk_client_set_state_internal(AXK_RTC_STATE_READY);
                    if (s_axk_callbacks.on_license_result) { s_axk_callbacks.on_license_result(true); }
                    s_axk_sending_audio = true;
                }
                break;

            default:
                if (msg.event == AXK_EVT_INT_WORD_HIT) {
                    printf("[BAIDU-RTC] INT_WORD_HIT: %.*s -> interrupt\r\n", (int)text_len, text);
                    axk_client_flush_audio();
                    if (s_axk_callbacks.on_dialog_state) {
                        s_axk_callbacks.on_dialog_state(AXK_RTC_DIALOG_LISTENING);
                    }
                } else {
                    printf("[BAIDU-RTC] Event: %.*s\r\n", (int)text_len, text);
                }
                break;
            }
            break;

        case AXK_RTC_MSG_QUESTION:
            if (s_axk_callbacks.on_asr_result) {
                s_axk_callbacks.on_asr_result(msg.text, msg.text_len, msg.is_final);
            }
            break;

        case AXK_RTC_MSG_ANSWER:
            if (s_axk_callbacks.on_answer) {
                s_axk_callbacks.on_answer(msg.text, msg.text_len, msg.is_final);
            }
            if (s_axk_callbacks.on_dialog_state && !msg.is_final) {
                s_axk_callbacks.on_dialog_state(AXK_RTC_DIALOG_THINKING);
            }
            break;

        default:
            /* 参数补全提示只记录，不当作业务动作。 */
            if (text_len >= 7 && memcmp(text, "[F_EX]:", 7) == 0) {
                printf("[BAIDU-RTC] F_EX: %.*s\r\n", (int)text_len, text);
                break;
            }
            /* 无 Baidu-RTC 前缀的消息——仅记录日志，不做业务处理。
             * 音量控制统一通过下方 [F]: 功能调用通道处理。 */
            if (text_len > 0 && text[0] == '{') {
                printf("[BAIDU-RTC] JSON text (len=%d): %.*s\r\n",
                       (int)text_len, (int)(text_len < 80 ? text_len : 80), text);
            }
            /* 百度 RTC [F]: 功能调用 */
            const char *f_pos = NULL;
            for (size_t si = 0; si + 4 <= text_len; si++) {
                if (memcmp(text + si, "[F]:", 4) == 0) {
                    f_pos = text + si;
                    break;
                }
            }
            if (f_pos) {
                printf("[BAIDU-RTC] [F]: found at offset=%d\r\n",
                       (int)(f_pos - text));
                const char *json_start = f_pos + 4;
                int json_len = (int)(text_len - (f_pos - text) - 4);
                printf("[BAIDU-RTC] [F]: json_len=%d (140≈full vol JSON)\r\n",
                       json_len);

                /* 本地路径补发统一动作：预编译命令层在本地只更新状态/回执，
                 * 不会发 mcp_set，需要这里驱动 M64 灯链并同步 CH32。 */
                axk_fc_publish_local(json_start, (size_t)json_len);

                /* 温湿度查询：本地读 M64 SHT30，CH32 模式用 CH32 上报的缓存 */
                if (axk_client_try_reply_sht30(json_start, (size_t)json_len)) {
                    printf("[BAIDU-RTC] [F]: handled get_sht30\r\n");
                    break;
                }

                /* 统一命令层优先：应用注册的回调自行解析并回执。
                 * 返回 true 表示已处理，跳过内置 adjust_volume/灯光分支。 */
                if (s_axk_fc_handler != NULL &&
                    s_axk_fc_handler(json_start, (size_t)json_len)) {
                    printf("[BAIDU-RTC] [F]: handled by app\r\n");
                    break;
                }

                                /* --- [F]: 功能调用 --- */

    int pct = 0;
    const char *action = "set";
    bool vol_handled = false;
    char sid_buf[32] = {0};

    cJSON *root = cJSON_Parse(json_start);
    if (root) {
        /* session_id（标准格式：顶层）*/
        cJSON *sid_json = cJSON_GetObjectItem(root, "session_id");
        if (sid_json && sid_json->valuestring) {
            int i = 0;
            const char *s = sid_json->valuestring;
            while (i < 31 && s[i] && s[i] != '"' && s[i] != '}') {
                sid_buf[i] = s[i]; i++;
            }
            sid_buf[i] = '\0';
        }

        /* function_name：标准格式在 content 中，旧格式在根节点 */
        char *fn_name = NULL;
        cJSON *param_list = NULL;
        cJSON *inner = NULL;
        cJSON *content_json = cJSON_GetObjectItem(root, "content");

        if (content_json && content_json->valuestring) {
            /* 百度 RTC 标准：content 是转义后的 JSON 字符串 */
            inner = cJSON_Parse(content_json->valuestring);
            if (inner) {
                cJSON *fn_json = cJSON_GetObjectItem(inner, "function_name");
                if (fn_json && fn_json->valuestring) { fn_name = fn_json->valuestring; }
                param_list = cJSON_GetObjectItem(inner, "parameter_list");
            }
        }
        /* 旧格式：function_name 位于根节点 */
        if (!fn_name) {
            cJSON *fn_json = cJSON_GetObjectItem(root, "function_name");
            if (fn_json && fn_json->valuestring) { fn_name = fn_json->valuestring; }
            if (!param_list) { param_list = cJSON_GetObjectItem(root, "arguments"); }
        }

        /* --- adjust_volume（音量调节）--- */
        if (fn_name && strcmp(fn_name, "adjust_volume") == 0) {
            vol_handled = true;
            printf("[BAIDU-RTC] [F]: adjust_volume (Baidu format)\r\n");

            if (param_list) {
                /* parameter_list：JSON 数组 [{key:val},...] 或对象 {key:val} */
                if (param_list->type == cJSON_Array) {
                    /* 数组格式：[{"mode":"set"}, {"value":75}] */
                    cJSON *item = NULL;
                    for (item = param_list->child; item != NULL; item = item->next) {
                        if (item->child && item->child->string) {
                            if (strcmp(item->child->string, "mode") == 0 &&
                                item->child->valuestring) {
                                if (strcmp(item->child->valuestring, "up") == 0)
                                    action = "up";
                                else if (strcmp(item->child->valuestring, "down") == 0)
                                    action = "down";
                                else
                                    action = "set";
                            }
                            if (strcmp(item->child->string, "value") == 0) {
                            int v = 0;
                            if (item->child->valuestring)
                                v = atoi(item->child->valuestring);
                            else if (item->child->type == cJSON_Number)
                                v = item->child->valueint;
                            if (v > 0 && v <= 100) { pct = v; }
                        }
                        }
                    }
                } else if (param_list->type == cJSON_Object) {
                    /* 对象格式：{mode: "set", value: 75} */
                    cJSON *mode  = cJSON_GetObjectItem(param_list, "mode");
                    cJSON *value = cJSON_GetObjectItem(param_list, "value");
                    if (mode && mode->valuestring) {
                        if (strcmp(mode->valuestring, "up") == 0) { action = "up"; }
                        else if (strcmp(mode->valuestring, "down") == 0) { action = "down"; }
                        else action = "set";
                    }
                    if (value) {
                    int v = 0;
                    if (value->valuestring)
                        v = atoi(value->valuestring);
                    else if (value->type == cJSON_Number)
                        v = value->valueint;
                    if (v > 0 && v <= 100) { pct = v; }
                }
                }
            }

            /* 执行音量操作 */
            if (strcmp(action, "up") == 0) {
                axk_volume_up();
                pct = axk_volume_get_pct_int();
            } else if (strcmp(action, "down") == 0) {
                axk_volume_down();
                pct = axk_volume_get_pct_int();
            } else {
                if (pct > 0 && pct <= 100) {
                    axk_volume_set_int(pct);
                } else {
                    pct = axk_volume_get_pct_int();
                }
            }
        }

        if (inner) { cJSON_Delete(inner); }
        cJSON_Delete(root);
    }

    /* cJSON 解析失败或非 adjust_volume -> strstr 兜底 */
    if (!vol_handled) {
        const char *fn_pos = strstr(json_start, "adjust_volume");
        if (fn_pos) {
            vol_handled = true;
            printf("[BAIDU-RTC] [F]: adjust_volume (strstr fallback)\r\n");
            const char *m_pos = strstr(json_start, "\"mode\":\"");
            if (!m_pos) { m_pos = strstr(json_start, "\\\"mode\\\":\\\""); }
            if (m_pos) {
                while (*m_pos && *m_pos != '"' && *m_pos != ':') m_pos++;
                if (*m_pos == '"') { m_pos++; }
                while (*m_pos == ':' || *m_pos == '"') m_pos++;
                if (strncmp(m_pos, "up", 2) == 0) { action = "up"; }
                else if (strncmp(m_pos, "down", 4) == 0) { action = "down"; }
                else action = "set";
            }
            const char *v_pos = strstr(json_start, "\"value\":");
            if (!v_pos) { v_pos = strstr(json_start, "\\\"value\\\":"); }
            if (v_pos) {
                while (*v_pos && *v_pos != ':' && *v_pos != '"') v_pos++;
                if (*v_pos == ':') { v_pos++; }
                while (*v_pos == ' ') v_pos++;
                int v = 0;
                while (*v_pos >= '0' && *v_pos <= '9') {
                    v = v * 10 + (*v_pos - '0'); v_pos++;
                }
                if (v > 0 && v <= 100) { pct = v; }
            }
            if (strcmp(action, "up") == 0) {
                axk_volume_up(); pct = axk_volume_get_pct_int();
            } else if (strcmp(action, "down") == 0) {
                axk_volume_down(); pct = axk_volume_get_pct_int();
            } else {
                if (pct > 0) { axk_volume_set_int(pct); }
                else pct = axk_volume_get_pct_int();
            }
        }
    }

    /* adjust_volume -> 发送 TTS + [F]: 结果 */
    if (vol_handled) {
        /* UART-MCP：音量变化通知 */
        AXK_LOGD("{\"role\":\"AI board\",\"msgType\":\"volume\",\"data\":%d,\"status\":\"OK\"}\r\n\r\n", pct);

        /* 若 cJSON 未提取到 sid_buf，则尝试 strstr */
        if (!sid_buf[0]) {
            const char *sid_search = strstr(json_start, "\"session_id\":\"");
            if (sid_search) {
                sid_search += 14; int i = 0;
                while (i < 31 && sid_search[i] && sid_search[i] != '"') {
                    sid_buf[i] = sid_search[i]; i++;
                }
                sid_buf[i] = '\0';
            }
        }
    if (sid_buf[0]) {
        static char tts_buf[64];
        snprintf(tts_buf, sizeof(tts_buf),
                 "[TTS]:好的，音量已调%s，当前%d%%",
                 (strcmp(action, "down") == 0) ? "小"
                 : (strcmp(action, "up") == 0) ? "大" : "整", pct);
        if (AXK_MUTEX_TRY_OR_SKIP(s_axk_ws_mutex, 1000)) {
            axk_websocket_client_write_data(&s_axk_ws_client,
                tts_buf, strlen(tts_buf), AXK_WS_OP_TEXT);
            axk_mutex_unlock(s_axk_ws_mutex);
        } else {
            printf("[BAIDU-RTC] ws busy, volume tts skipped\r\n");   /* 拿不到锁就跳过 */
        }
        static char result[128];
        snprintf(result, sizeof(result),
            "[F]:{\"session_id\":\"%s\","
            "\"result\":\"ok\","
            "\"message\":\"音量已调至%d%%\"}",
            sid_buf, pct);
        if (AXK_MUTEX_TRY_OR_SKIP(s_axk_ws_mutex, 1000)) {
            axk_websocket_client_write_data(&s_axk_ws_client,
                result, strlen(result), AXK_WS_OP_TEXT);
            axk_mutex_unlock(s_axk_ws_mutex);
        } else {
            printf("[BAIDU-RTC] ws busy, volume result skipped\r\n");
        }
        printf("[BAIDU-RTC] [F]: sent volume result for sid=%s\r\n", sid_buf);
    }
} else {
    /* 非 adjust_volume → 开灯 / 关灯 / 未知功能调用 */
    const char *sid_s = strstr(json_start, "\"session_id\":\"");
    char sid_buf[32] = {0};
    if (sid_s) {
        sid_s += 14; int i = 0;
        while (i < 31 && sid_s[i] && sid_s[i] != '"') {
            sid_buf[i] = sid_s[i]; i++;
        }
        sid_buf[i] = '\0';
    }
    if (strstr(json_start, "turn_on_light")) {
        printf("[BAIDU-RTC] [F]: matched turn_on_light\r\n");
        if (sid_buf[0]) {
            static char result_on[128];
            snprintf(result_on, sizeof(result_on),
                "[F]:{\"session_id\":\"%s\","
                "\"result\":\"ok\","
                "\"message\":\"灯已打开\"}", sid_buf);
            if (AXK_MUTEX_TRY_OR_SKIP(s_axk_ws_mutex, 1000)) {
                axk_websocket_client_write_data(&s_axk_ws_client,
                    result_on, strlen(result_on), AXK_WS_OP_TEXT);
                axk_mutex_unlock(s_axk_ws_mutex);
            } else {
                printf("[BAIDU-RTC] ws busy, light-on result skipped\r\n");   /* 跳过而非误释放 */
            }
        }
        s_axk_tts_server_received = false;
        snprintf(s_axk_tts_delay_text, sizeof(s_axk_tts_delay_text),
                 "[TTS]:好的，灯已打开");
        if (s_axk_tts_delay_timer) {
            axk_timer_change_period(s_axk_tts_delay_timer,
                1500);
            axk_timer_start(s_axk_tts_delay_timer);
        }
    } else if (strstr(json_start, "turn_off_light")) {
        printf("[BAIDU-RTC] [F]: matched turn_off_light\r\n");
        if (sid_buf[0]) {
            static char result_off[128];
            snprintf(result_off, sizeof(result_off),
                "[F]:{\"session_id\":\"%s\","
                "\"result\":\"ok\","
                "\"message\":\"灯已关闭\"}", sid_buf);
            if (AXK_MUTEX_TRY_OR_SKIP(s_axk_ws_mutex, 1000)) {
                axk_websocket_client_write_data(&s_axk_ws_client,
                    result_off, strlen(result_off), AXK_WS_OP_TEXT);
                axk_mutex_unlock(s_axk_ws_mutex);
            } else {
                printf("[BAIDU-RTC] ws busy, light-off result skipped\r\n");  /* 跳过而非误释放 */
            }
        }
        s_axk_tts_server_received = false;
        snprintf(s_axk_tts_delay_text, sizeof(s_axk_tts_delay_text),
                 "[TTS]:好的，灯已关闭");
        if (s_axk_tts_delay_timer) {
            axk_timer_change_period(s_axk_tts_delay_timer,
                1500);
            axk_timer_start(s_axk_tts_delay_timer);
        }
    } else {
        printf("[BAIDU-RTC] [F]: unknown function in json\r\n");
    }
}
            } else {
                char hex_buf[193];  /* 64 字节 * 3 字符 + 1 个空字符 */
                size_t hex_len = 0;
                size_t dump_len = (text_len < 64) ? text_len : 64;
                for (size_t di = 0; di < dump_len; di++) {
                    hex_len += snprintf(hex_buf + hex_len,
                        sizeof(hex_buf) - hex_len,
                        "%02x ", (unsigned char)text[di]);
                }
                printf("[BAIDU-RTC] Other text(len=%d): %s\r\n",
                         (int)text_len, hex_buf);
            }
            break;
        }
        break;
    }

    case AXK_WS_OP_BINARY:
        /* 退出后，丢弃所有残留 TTS 帧 */
        if (s_axk_discard_tts) {
            break;
        }
        /* 唤醒词打断后丢弃残留音乐帧——
         * 服务端音乐流不会被 [B]:[BEGIN] 停止，帧仍会持续到达，
         * 若不丢弃会与系统提示音/新 TTS 在环形缓冲中混流 */
        if (s_axk_interrupt_pending) {
            break;
        }
        /* 待切换期间丢弃音乐帧：语音排空前不入缓冲，避免混流 */
        if (s_axk_music_pending) {
            break;
        }
        /* Opus 透传（ac=opus）：下行 Opus → opus_decode → 环形缓冲 */
        if (message->payload_len > 0) {
            if (g_axk_opus_decoder && g_axk_output_buffer) {
                /* 在锁内快照解码后的 PCM，释放锁前拷贝出来 */
                static opus_int16 s_pcm_snapshot[AXK_BUFFER_SAMPLES];
                if (g_axk_decoder_mutex) xSemaphoreTake(g_axk_decoder_mutex, portMAX_DELAY);
                int samples = opus_decode(g_axk_opus_decoder,
                    (const unsigned char *)message->payload,
                    (int)message->payload_len,
                    g_axk_output_buffer, AXK_BUFFER_SAMPLES, 0);
                /* B：采样数必须是 32 对齐（16kHz：10ms=160，20ms=320）；
                 * 负值 = 解码错误需要复位；0 = 静音帧，跳过 */
                if (samples <= 0 || (samples & 0x1F) != 0) {
                    if (samples < 0) {
                        printf("[BAIDU-RTC] decode err samples=%d, reset decoder\r\n", samples);
                        opus_decoder_ctl(g_axk_opus_decoder, OPUS_RESET_STATE);
                    } else {
                        printf("[BAIDU-RTC] decode abnormal samples=%d, skip frame\r\n", samples);
                    }
                } else {
                    if (samples > AXK_BUFFER_SAMPLES) {
                        samples = AXK_BUFFER_SAMPLES;
                    }
                    memcpy(s_pcm_snapshot, g_axk_output_buffer,
                           samples * (int)sizeof(opus_int16));
                }
                if (g_axk_decoder_mutex) xSemaphoreGive(g_axk_decoder_mutex);
                if (samples > 0 && (samples & 0x1F) == 0) {
                    int total_bytes = samples * (int)sizeof(opus_int16);
                    char *p = (char *)s_pcm_snapshot;
                    while (total_bytes >= AXK_VB6824_PCM_CHUNK_SIZE) {
                        axk_ring_put((const uint8_t *)p);
                        p += AXK_VB6824_PCM_CHUNK_SIZE;
                        total_bytes -= AXK_VB6824_PCM_CHUNK_SIZE;
                    }
                }
            }
        }
        break;

    default:
        printf("[BAIDU-RTC] Unknown opcode: %lu\r\n", (unsigned long)message->opcode);
        break;
    }

}

// WebSocket close 回调。
static void axk_client_onclose_static(void *websocket, int code, const char *message) {
    axk_websocket_client_t *client = (axk_websocket_client_t *)websocket;
    printf("[BAIDU-RTC] WS closed, fd=%d code=%d msg=%s\r\n", client->fd, code, message);
    s_axk_sending_audio = false;
    axk_client_set_state_internal(AXK_RTC_STATE_DISCONNECTED);
}

// WebSocket error 回调。
static void axk_client_onerror_static(void *websocket, const char *message) {
    axk_websocket_client_t *client = (axk_websocket_client_t *)websocket;
    printf("[BAIDU-RTC] WS error, fd=%d msg=%s\r\n", client->fd, message);
    axk_client_notify_error(message);
}

/*===========================================================================
 * 事件回调
 *===========================================================================*/

// 设置应用事件回调。
void axk_client_set_callbacks(const axk_rtc_event_callbacks_t *callbacks) {
    if (callbacks) {
        memcpy(&s_axk_callbacks, callbacks, sizeof(s_axk_callbacks));
    } else {
        memset(&s_axk_callbacks, 0, sizeof(s_axk_callbacks));
    }
}

// 注册 [F]: 原始功能调用回调；应用返回 true 表示已处理并自行回执。
void axk_client_set_fc_handler(axk_rtc_fc_handler_t handler) {
    s_axk_fc_handler = handler;
}

// 获取当前连接状态。
axk_rtc_state_t axk_client_get_state(void) {
    return s_axk_state;
}

/*===========================================================================
 * 音频流水线——上行（语音器件麦克风 Opus 帧 → WebSocket）
 *===========================================================================*/

// 按固定帧长（AXK_RTC_AUDIO_FRAME_SIZE）向服务器发送一段音频缓冲；主路径使用 axk_client_send_opus()。
void axk_client_send_audio(const uint8_t *pcm_data) {
    if (!s_axk_sending_audio || s_axk_state != AXK_RTC_STATE_READY) { return; }

    /* 发送锁限时获取：避免异常路径长期占用导致看门狗复位 */
    if (axk_mutex_lock(s_axk_ws_mutex, 1000) == -1) {
        printf("[BAIDU-RTC] WARNING: ws_mutex timeout in send_audio\r\n");
        return;
    }
    axk_websocket_client_write_data(&s_axk_ws_client, (const char *)pcm_data,
                                  AXK_RTC_AUDIO_FRAME_SIZE, AXK_WS_OP_BINARY);
    axk_mutex_unlock(s_axk_ws_mutex);
}

// 向服务器发送 Opus 编码的音频数据；非阻塞，拿不到发送锁时丢弃本帧。
void axk_client_send_opus(const uint8_t *opus_data, size_t len) {
    if (!s_axk_sending_audio || s_axk_state != AXK_RTC_STATE_READY) { return; }

    /* 非阻塞：锁不可用时丢弃本帧 */
    if (axk_mutex_lock(s_axk_ws_mutex, 0) == -1) {
        s_axk_uplink_drop_count++;
        return;
    }

    if (axk_websocket_client_write_data(&s_axk_ws_client,
                                        (const char *)opus_data,
                                        (int)len,
                                        AXK_WS_OP_BINARY) < 0) {
        s_axk_uplink_drop_count++;
    }
    axk_mutex_unlock(s_axk_ws_mutex);
}

// 检查音频发送当前是否已启用。
bool axk_client_is_sending_audio(void) {
    return s_axk_sending_audio;
}

// 启用或禁用音频发送。
void axk_client_set_sending_audio(bool enable) {
    if (enable && s_axk_uplink_suppressed) {
        printf("[BAIDU-RTC] Audio sending: ON ignored (session exiting)\r\n");
        return;
    }
    s_axk_sending_audio = enable;
    printf("[BAIDU-RTC] Audio sending: %s\r\n", enable ? "ON" : "OFF");
}

// 会话退出期间锁住上行；退出语音/TTS_END/超时兜底都不能再打开麦克风。
void axk_client_set_uplink_suppressed(bool suppressed) {
    s_axk_uplink_suppressed = suppressed;
    if (suppressed) {
        s_axk_sending_audio = false;
    }
}

/*===========================================================================
 * 音频流水线——下行（WebSocket 二进制帧 → Opus 解码 → PCM → 环形缓冲）
 *===========================================================================*/

// ABI 兼容桩函数：下行音频在 axk_client_onmessage_static 内直接 opus_decode 并入环形缓冲。
void axk_client_recv_audio(const uint8_t *pcm_data, size_t len) {
    (void)pcm_data; (void)len;  /* 未使用：下行音频走 opus_decode 路径 */
}

// 检查环形缓冲区中是否有音频数据。
bool axk_client_has_audio(void) {
    return (axk_ring_count() > 0);
}

/* WebSocket 心跳：发送 AXK_WS_OP_PING 控制帧，防止空闲时被服务器断开 */
// 发送 WebSocket AXK_WS_OP_PING 心跳。
void axk_client_send_heartbeat(void) {
    if (s_axk_ws_client.fd < 0) { return; }
    if (s_axk_ws_client.state == 0) { return; }
    if (axk_mutex_lock(s_axk_ws_mutex, 1000) == -1) { return; }
    uint8_t payload[] = "hb";
    axk_websocket_client_send_control_frame(&s_axk_ws_client, AXK_WS_OP_PING, "AXK_WS_OP_PING", payload, 2);
    axk_mutex_unlock(s_axk_ws_mutex);
}

// 清空音频环形缓冲区并复位状态。
void axk_client_flush_audio(void) {
    s_axk_flush_requested = true;
    s_axk_tts_active = false;
    s_axk_tts_end_pending = false;
    s_axk_music_active = false;
    s_axk_music_pending = false;  /* 打断/flush 清 pending, 否则新 TTS 帧被 BINARY 门控丢弃 */
    s_axk_music_announced = false;  /* 打断/flush 同时清预告, 防止后续 TTS_END 被误门控 */
    s_axk_interrupt_pending = true;  /* 打断后丢弃残留帧，等待新的 TTS */
    axk_ring_flush();
    printf("[BAIDU-RTC] Audio flushed\r\n");
}

// 设置音乐流激活状态（打断路径会显式复位）。
void axk_client_set_music_active(bool active) {
    s_axk_music_active = active;
}

// 丢弃所有待处理 TTS 帧，防止断开后播放过期数据。
void axk_client_discard_tts(void) {
    s_axk_discard_tts = true;
    axk_ring_flush();
    printf("[BAIDU-RTC] TTS discard mode ON\r\n");
}

// 复位 TTS 丢弃标志。
void axk_client_discard_tts_reset(void) {
    s_axk_discard_tts = false;
}

// 复位 PCM 累积计数器，防止跨会话帧错位。
void axk_client_reset_pcm_acc(void) {
    /* ac=opus：无需 PCM 累积 */
}

// 清除 interrupt_pending 标志（在 TTS 打断处理完成后调用）。
void axk_client_clear_interrupt_pending(void) {
    s_axk_interrupt_pending = false;
}

/*===========================================================================
 * 下行音频播放任务
 *
 * 640B PCM 帧 → 拆分为 2 块送入语音器件：
 *   上半 320B → axk_pal_audio_play() → vTaskDelay(10ms)
 *   下半 320B → axk_pal_audio_play() → vTaskDelay(10ms)
 * 每帧共 20ms
 *
 * 播放开始前预缓冲 15 个半帧（150 ms），防止欠载。
 *===========================================================================*/

// 音频播放任务：环形缓冲 -> 语音器件。
void axk_client_play_task(void *param) {
    (void)param;
    uint16_t g_axk_audio_id = 0;
    uint32_t xLastWakeTime;
    bool     playing = false;           /* 播放状态 */
    int      stable_ticks = 0;          /* axk_ring_count 稳定计数 */
    int      prev_rc = 0;              /* 上一轮 axk_ring_count */
    uint32_t music_pending_t0 = 0;   /* music_pending 且缓冲持续为空的起始时刻 */
    uint32_t music_announced_t0 = 0; /* music_announced 的起始时刻，超时恢复上行 */
    uint8_t half[AXK_VB6824_PCM_CHUNK_SIZE + 4];
    uint32_t frames_this_burst = 0;  /* 本轮连续播放的半帧数，用于停顿退避 */
    static int burst_pauses = 0;     /* 累积停顿次数，决定重新预缓冲的深度 */

    s_axk_play_running = true;
    printf("[BAIDU-RTC] Play started\r\n");

    while (s_axk_play_running) {
        /* 非阻塞退出检查 */

        /* 本地提示音（"配网模式"等）播放期间不向语音模块写任何帧：
         * 服务器播放任务的欠载静音填充同样会与提示音交织，把提示音切成
         * 10ms 碎片，听感是持续撕裂，故此处统一让出音频通道。 */
        if (g_axk_sys_voic_playing) {
            axk_task_delay_ms(10);
            continue;
        }

        if (s_axk_flush_requested) {
            s_axk_flush_requested = false;
            axk_ring_flush();
            s_axk_silence_streak = 0;
            uint8_t silence[AXK_VB6824_PCM_CHUNK_SIZE + 2] = {0};
            axk_pal_audio_play((uint8_t *)silence, AXK_VB6824_PCM_CHUNK_SIZE + 2);
            playing = false;
            stable_ticks = 0;
            prev_rc = 0;
            s_axk_tts_active = false;       /* flush 时清除 TTS 状态 */
            s_axk_tts_end_pending = false;
            s_axk_music_active = false;
            frames_this_burst = 0;

            continue;
        }

        /* 打断后丢弃残留帧，等待新的 TTS 到达 */
        if (s_axk_interrupt_pending) {
            if (axk_ring_count() > 0) {
                axk_ring_flush();  /* 直接丢弃残留帧 */
                s_axk_silence_streak = 0;
            }
            axk_task_delay_ms(10);
            continue;
        }

        /* 已宣告但 begin 始终未到达（服务端资源故障）——15s 后释放。
         * 语音播报/尾部排空/音乐激活期间不计时也不开上行：
         * 长导读超过 15s 时若照常释放，会把 TTS 回采上传。 */
        if (s_axk_music_announced) {
            if (s_axk_tts_active || s_axk_tts_end_pending || s_axk_music_active) {
                music_announced_t0 = 0;
            } else if (music_announced_t0 == 0) {
                music_announced_t0 = axk_task_get_tick_ms();
            } else if ((axk_task_get_tick_ms() - music_announced_t0) >= 15000) {
                s_axk_music_announced = false;
                music_announced_t0 = 0;
                axk_client_set_sending_audio(true);  /* 恢复上行，用户可再次说话 */
                printf("[BAIDU-RTC] music announced timeout, uplink restored\r\n");
            }
        } else {
            music_announced_t0 = 0;
        }

        /* 兜底：语音缓冲持续低水位超过时限仍未排空时强制切换，避免长时间停播 */
        if (s_axk_music_pending) {
            if (axk_ring_count() <= 2) {
                if (music_pending_t0 == 0) {
                    music_pending_t0 = axk_task_get_tick_ms();
                } else if ((axk_task_get_tick_ms() - music_pending_t0) >= MUSIC_PENDING_TIMEOUT_MS) {
                    printf("[BAIDU-RTC] Music pending timeout, force switch\r\n");
                    s_axk_music_pending = false;
                    s_axk_tts_end_pending = false;  /* 强制切换清残留, 防音乐期低水位暂停被抑制 */
                    music_pending_t0 = 0;
                    if (g_axk_opus_decoder) {
                        if (g_axk_decoder_mutex) xSemaphoreTake(g_axk_decoder_mutex, portMAX_DELAY);
                        opus_decoder_ctl(g_axk_opus_decoder, OPUS_RESET_STATE);
                        if (g_axk_decoder_mutex) xSemaphoreGive(g_axk_decoder_mutex);
                    }
                    s_axk_music_active = true;
                    s_axk_tts_active = true;
                    s_axk_interrupt_pending = false;
                    s_axk_tts_prebuf_high = true;
                }
            } else {
                music_pending_t0 = 0;  /* ring 还有数据仍在排空, 重新计时 */
            }
        } else {
            music_pending_t0 = 0;
        }

        int rc = axk_ring_count();

        /* --- 等待：累积数据，检查稳定性 --- */
        if (!playing) {
            int prebuf_min;
            int timeout_min;
            if (burst_pauses == 0) {
                /* 首次播放：150ms 起播 */
                prebuf_min = AXK_PREBUF_START;
            } else if (burst_pauses == 1) {
                /* 轻度抖动：浅层回填以快速恢复 */
                prebuf_min = AXK_PREBUF_REFILL_1;
            } else if (burst_pauses == 2) {
                /* 中度抖动：中等回填 */
                prebuf_min = AXK_PREBUF_REFILL_2;
            } else {
                /* 频繁停顿：通过指数退避进行深度回填 */
                prebuf_min = AXK_PREBUF_REFILL_N;
            }
            if (s_axk_tts_prebuf_high && prebuf_min < AXK_PREBUF_REFILL_1) {
                /* TTS 是连续长流，起播水位不低于一次回填的水位 */
                prebuf_min = AXK_PREBUF_REFILL_1;
            }
            /* 超时兜底深度与回填表绑定（半帧，最小 8）——
             * 防止数据到达速度慢于消费速度时产生停顿振荡 */
            timeout_min = (prebuf_min / 2 < 8) ? 8 : (prebuf_min / 2);
            if (rc >= prebuf_min) {
                /* 缓冲充足，立即开始播放（段间续播采用较低阈值）*/
                xLastWakeTime = xTaskGetTickCount();
                playing = true;
            } else if (rc > 0 && rc == prev_rc) {
                stable_ticks++;
                /* 数据停止增长且已有起播水位：立即开播，避免整段等待 */
                if (stable_ticks >= 3 && rc >= AXK_PREBUF_START) {
                    xLastWakeTime = xTaskGetTickCount();
                    playing = true;
                } else if (stable_ticks >= 15 && rc >= timeout_min) {
                    /* 超时兜底：数据到达过慢（150ms 无增长），按回填下限播放 */
                    xLastWakeTime = xTaskGetTickCount();
                    playing = true;
                } else {
                    axk_task_delay_ms(10);
                    continue;
                }
            } else {
                stable_ticks = 0;
                prev_rc = rc;
                axk_task_delay_ms(10);
                continue;
            }
        }

        /* --- 播放中：10ms tick 消费 --- */
        vTaskDelayUntil(&xLastWakeTime, pdMS_TO_TICKS(AXK_VB6824_PCM_CHUNK_MS));
        memset(half, 0, sizeof(half));

        if (axk_ring_get(half)) {
            s_axk_silence_streak = 0;  /* 已恢复真实数据 */
            /* 本地提示音播放中：不向语音模块写数据，两路数据交错会切碎提示音 */
            if (g_axk_sys_voic_playing) {
                continue;
            }
            g_axk_audio_id++;
            axk_pal_audio_play((uint8_t *)half, AXK_VB6824_PCM_CHUNK_SIZE + 2);
            frames_this_burst++;
            /* 低水位主动暂停：保持缓冲余量，避免连续欠载 */
            int rc_now = axk_ring_count();
            if (rc_now <= 2 && !s_axk_tts_end_pending) {
                playing = false;
                stable_ticks = 0;
                prev_rc = 0;
                burst_pauses++;
                s_axk_play_lowwater_count++;
                frames_this_burst = 0;
                continue;
            }
        } else {
            /* 欠载：填充一个静音半帧，保持语音器件时间轴活跃 */
            memset(half, 0, AXK_VB6824_PCM_CHUNK_SIZE + 2);
            axk_pal_audio_play((uint8_t *)half, AXK_VB6824_PCM_CHUNK_SIZE + 2);
            s_axk_silence_streak++;
            if (s_axk_silence_streak < 3) {
                /* 30ms 内恢复：保持播放，不暂停 */
                continue;
            }
            /* 服务端数据尚未播完就断流（非正常排空）→ 记为一次播放欠载 */
            if (!s_axk_tts_end_pending) {
                s_axk_play_underrun_count++;
            }
            s_axk_silence_streak = 0;
            /* 缓冲已排空：清除待定的 TTS_END 标志 */
            if (s_axk_tts_end_pending) {
                s_axk_tts_active = false;
                s_axk_tts_end_pending = false;
            }
            /* 缓冲已排空且音乐待播放：执行导读到音乐的切换 */
            if (s_axk_music_pending && !s_axk_tts_active && axk_ring_count() == 0) {
                printf("[BAIDU-RTC] TTS drained, switch to music\r\n");
                s_axk_music_pending = false;
                if (g_axk_opus_decoder) {
                    if (g_axk_decoder_mutex) xSemaphoreTake(g_axk_decoder_mutex, portMAX_DELAY);
                    opus_decoder_ctl(g_axk_opus_decoder, OPUS_RESET_STATE);
                    if (g_axk_decoder_mutex) xSemaphoreGive(g_axk_decoder_mutex);
                }
                s_axk_music_active = true;
                s_axk_tts_active = true;
                s_axk_interrupt_pending = false;
                s_axk_tts_prebuf_high = true;
            }
            /* 环形缓冲排空 → 回到等待状态，输出突发统计 */
            burst_pauses++;
            /* 单轮连续播放量较大说明链路稳定：停顿退避减半，尽快恢复播放 */
            if (frames_this_burst > 100) {
                burst_pauses /= 2;
            }
            frames_this_burst = 0;
            playing = false;
            stable_ticks = 0;
            prev_rc = 0;
        }
    }

    printf("[BAIDU-RTC] Play exit\r\n");
    axk_task_delete(NULL);
}

/*===========================================================================
 * 文本消息发送
 *===========================================================================*/

// 向服务器发送文本查询。
void axk_client_send_text(const char *text) {
    if (!text || s_axk_state != AXK_RTC_STATE_READY) { return; }

    char buf[512];
    int len = axk_protocol_build_text_query(buf, sizeof(buf), text);

    axk_mutex_lock(s_axk_ws_mutex, 0xFFFFFFFF);
    axk_websocket_client_write_data(&s_axk_ws_client, buf, len, AXK_WS_OP_TEXT);
    axk_mutex_unlock(s_axk_ws_mutex);
    printf("[BAIDU-RTC] Sent text: %s\r\n", buf);
}

// 向服务器发送 TTS 命令。
void axk_client_send_tts(const char *text) {
    if (!text || s_axk_state != AXK_RTC_STATE_READY) { return; }

    char buf[512];
    int len = axk_protocol_build_tts_play(buf, sizeof(buf), text);

    axk_mutex_lock(s_axk_ws_mutex, 0xFFFFFFFF);
    axk_websocket_client_write_data(&s_axk_ws_client, buf, len, AXK_WS_OP_TEXT);
    axk_mutex_unlock(s_axk_ws_mutex);
    printf("[BAIDU-RTC] Sent TTS: %s\r\n", buf);
}

// 发送中止（打断）命令。
void axk_client_send_abort(void) {
    if (s_axk_state != AXK_RTC_STATE_READY) { return; }

    char buf[64];
    int len = axk_protocol_build_abort(buf, sizeof(buf));

    axk_mutex_lock(s_axk_ws_mutex, 0xFFFFFFFF);
    axk_websocket_client_write_data(&s_axk_ws_client, buf, len, AXK_WS_OP_TEXT);
    axk_mutex_unlock(s_axk_ws_mutex);
    printf("[BAIDU-RTC] Sent abort\r\n");
}

// 带互斥锁向 WebSocket 写入数据。
int axk_client_ws_write(const char *data, size_t len, bool is_binary) {
    int op = is_binary ? AXK_WS_OP_BINARY : AXK_WS_OP_TEXT;
    if (s_axk_ws_mutex == NULL) {
        return -1;
    }
    AXK_MUTEX_LOCK_OR_RETURN(s_axk_ws_mutex, 0xFFFFFFFF);
    int ret = axk_websocket_client_write_data(&s_axk_ws_client, data, len, op);
    axk_mutex_unlock(s_axk_ws_mutex);
    return ret;
}

// 尝试向 WebSocket 写入数据（非阻塞）。
// 返回码: >0=成功(写入字节数), -1=mutex句柄NULL, -2=锁竞争(0超时), -3=WS非OPEN, -4=write失败
int axk_client_ws_write_try(const char *data, size_t len, bool is_binary) {
    int op = is_binary ? AXK_WS_OP_BINARY : AXK_WS_OP_TEXT;
    if (s_axk_ws_mutex == NULL) {
        return -1;
    }
    if (axk_mutex_lock(s_axk_ws_mutex, 0) != 0) {
        /* 诊断: 锁被占用, 打印持有者任务名定位竞争源 */
#if defined(INCLUDE_xSemaphoreGetMutexHolder) && (INCLUDE_xSemaphoreGetMutexHolder == 1)
        TaskHandle_t holder = xSemaphoreGetMutexHolder((SemaphoreHandle_t)s_axk_ws_mutex);
        if (holder != NULL) {
            printf("[BAIDU-RTC] ws_write_try: mutex held by [%s], caller=[%s]\r\n",
                   pcTaskGetName(holder), pcTaskGetName(NULL));
        } else
#endif
        {
            printf("[BAIDU-RTC] ws_write_try: mutex busy, caller=[%s]\r\n",
                   pcTaskGetName(NULL));
        }
        return -2;
    }
    if ((s_axk_ws_client.state & AXK_WS_STATE_OPEN) == 0) {
        axk_mutex_unlock(s_axk_ws_mutex);
        printf("[BAIDU-RTC] ws_write_try: WS not OPEN (state=0x%x)\r\n",
               (unsigned int)s_axk_ws_client.state);
        return -3;
    }
    int ret = axk_websocket_client_write_data(&s_axk_ws_client, data, len, op);
    if (ret < 0) {
        printf("[BAIDU-RTC] ws_write_try: write failed (errno=%d)\r\n", errno);
        axk_mutex_unlock(s_axk_ws_mutex);
        return -4;
    }
    axk_mutex_unlock(s_axk_ws_mutex);
    return ret;
}

// 从 WebSocket 读取数据。
int axk_client_ws_read(void) {
    return axk_websocket_client_read_data(&s_axk_ws_client);
}

// 查询发送通道是否已连续受阻到判定为不可用。
bool axk_client_tx_stalled(void) {
    return axk_websocket_client_tx_stalled(&s_axk_ws_client);
}

// 查询心跳是否已超出应答时限（链路静默失效）。
bool axk_client_heartbeat_lost(void) {
    return axk_websocket_client_heartbeat_lost(&s_axk_ws_client,
                                               AXK_WS_HEARTBEAT_TIMEOUT_MS);
}

// 查询最近一次心跳往返时长（毫秒），无有效数据时返回 -1。
int axk_client_get_link_rtt_ms(void) {
    if (s_axk_ws_client.last_pong_rtt_ms == 0) {
        return -1;
    }
    return (int)s_axk_ws_client.last_pong_rtt_ms;
}

// 查询播放欠载累计次数。
uint32_t axk_client_get_play_underrun_count(void) {
    return s_axk_play_underrun_count;
}

// 查询上行丢帧累计次数。
uint32_t axk_client_get_uplink_drop_count(void) {
    return s_axk_uplink_drop_count;
}

// 检查 TTS 当前是否正在播放（供音量模块使用，避免硬件冲突）。
bool axk_client_is_tts_active(void) {
    return s_axk_tts_active;
}

// 获取 WebSocket 文件描述符。
int axk_client_get_fd(void) {
    return s_axk_ws_client.fd;
}
