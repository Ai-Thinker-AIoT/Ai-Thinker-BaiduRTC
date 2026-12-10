/**
 * @file    axk_rtc_audio.c
 * @brief   百度 RTC 系统语音提示音播放实现。
 * @author  Master-Yang
 * @date    2026-07-21
 * @version 1.0.0
 *
 * 功能列表：
 *   1. axk_audio_play_sys_task()          -- 系统语音提示音播放任务。
 *   2. axk_audio_play_sys_voic_with_pcm() -- Opus 解码 + PAL 音频播放。
 *   3. axk_audio_set_sys_voic_index()     -- 设置播放索引标志。
 *   4. axk_audio_play_sys_voic()          -- 带 g_axk_enable_asr 控制的封装函数。
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"

#include "axk_pal/axk_pal.h"
#include "axk_pal/axk_pal_audio.h"
#include "opus/opus.h"

#include "axk_config.h"
#include "axk_rtc_audio.h"
#include "axk_rtc_client.h"
#include "axk_rtc_protocol.h"

/* 来自 axk_rtc_hw.h 的平台相关外部变量声明 */
extern axk_mutex_handle_t g_axk_decoder_mutex;
extern OpusDecoder         *g_axk_opus_decoder;
extern opus_int16          *g_axk_output_buffer;
#define BUFFER_SAMPLES     (320*3)
extern uint16_t             g_axk_audio_id;
extern uint8_t              g_axk_enable_asr;

/*===========================================================================
 * 系统语音播放状态
 *===========================================================================*/
uint8_t g_axk_sys_voic_playing = 0;

/* 系统语音播放状态：0=空闲，1=正在播。停止请求用于 OTA 独占时打断当前提示音。 */
static volatile uint8_t s_axk_sys_voic_is_playing = 0;
static volatile uint8_t s_axk_sys_voic_stop = 0;
/* OTA 独占标志：为真时普通系统提示音不再排队，OTA 与恢复出厂提示音仍允许。 */
static volatile uint8_t s_axk_audio_ota_suspend = 0;

/* 集成方注入的语音提示表（index 1..count）*/
static const axk_voic_entry_t *s_axk_voic_table = NULL;
static int                    s_axk_voic_count = 0;

/* 异步播放请求：ASR/UART 回调只置位，由系统播放任务在空闲时播放。 */
static volatile uint8_t s_axk_voic_request = 0;

/* 异步音量请求：播放中不切 PA，空闲时在下一句回复前应用。 */
static volatile uint8_t s_axk_volume_request = 0;
static volatile uint8_t s_axk_volume_request_valid = 0;

// 异步请求应用语音器件音量，不阻塞调用上下文。
void axk_audio_request_volume(uint8_t level)
{
    s_axk_volume_request = level;
    s_axk_volume_request_valid = 1;
}

// 异步请求播放系统语音，不阻塞调用上下文。
void axk_audio_request_voic(uint8_t index)
{
    s_axk_voic_request = index;
}

// 系统语音是否正在播放或存在待播请求。
bool axk_audio_is_busy(void)
{
    return (g_axk_sys_voic_playing != 0) || (s_axk_voic_request != 0);
}

// 注入系统语音提示表。
void axk_audio_set_voic_table(const axk_voic_entry_t *table, int count)
{
    if (table == NULL || count <= 0) {
        return;
    }
    s_axk_voic_table = table;
    s_axk_voic_count = count;
}

// 查询某个语音索引是否有可播放音频（空槽/越界返回 0）。
int axk_audio_is_voic_available(int index)
{
    if (s_axk_voic_table == NULL || index < 1 || index > s_axk_voic_count) {
        return 0;
    }
    return (s_axk_voic_table[index - 1].data != NULL &&
            s_axk_voic_table[index - 1].len > 0) ? 1 : 0;
}


/*===========================================================================
 * axk_audio_play_sys_voic_with_pcm — Opus 解码 + PAL 音频播放
 *===========================================================================*/
/**
 * @brief 按 10 ms 节拍送一帧 PCM，落后时不补发积压。
 *
 * vTaskDelayUntil 以上一次唤醒时间为基准；任务被抢占（起热点、扫描）后返回，
 * 它会把落后的每一个周期都立即放行，形成一次突发补发。语音核来不及消费就
 * 溢出（日志 over）并导致后续帧校验失败（crc error），听感是播到一半卡一下。
 * 落后超过 30 ms 时直接把基准对齐到当前时间，宁可略慢也不突发。
 */
static void axk_audio_pace_wait(TickType_t *last_wake)
{
    TickType_t now = xTaskGetTickCount();

    if (now - *last_wake > pdMS_TO_TICKS(30)) {
        *last_wake = now;
    }
    vTaskDelayUntil(last_wake, pdMS_TO_TICKS(10));
}

// 播放系统语音：Opus 解码并进行音频输出。
void axk_audio_play_sys_voic_with_pcm(int index) {
    if (s_axk_voic_table == NULL || index < 1 || index > s_axk_voic_count) {
        printf("[AUDIO] voic table not ready or bad index: %d\r\n", index);
        return;
    }
    const axk_voic_entry_t *entry = &s_axk_voic_table[index - 1];
    const uint8_t *p_data = entry->data;
    int frame_count = (int)(entry->len / 40);
    if (frame_count <= 0) {
        printf("[AUDIO] voic data empty: %d\r\n", index);
        return;
    }

    /* 等待上一次播放完成 */
    while (0 != s_axk_sys_voic_is_playing) {
        axk_task_delay_ms(20);
    }
    s_axk_sys_voic_is_playing = 1;
    axk_task_delay_ms(20);

    printf("[AUDIO] play sys voic index: %d, frames: %d\r\n", index, frame_count);

    /* 冷启动后预充语音器件编解码器，避免首音节丢失 */
    static uint8_t s_silence[322] = {0};
    for (int s = 0; s < 10; s++) {
        if (s_axk_sys_voic_stop) {
            break;
        }
        axk_pal_audio_play(s_silence, 322);
        vTaskDelay(pdMS_TO_TICKS(10));
    }

    TickType_t xLastWakeTime = xTaskGetTickCount();

    /* 在整段音频流开始前重置一次解码器，保持帧间预测连贯 */
    if (g_axk_decoder_mutex) xSemaphoreTake(g_axk_decoder_mutex, portMAX_DELAY);
    if (g_axk_opus_decoder) opus_decoder_ctl(g_axk_opus_decoder, OPUS_RESET_STATE);
    if (g_axk_decoder_mutex) xSemaphoreGive(g_axk_decoder_mutex);

    for (int i = 0; i < frame_count; i++) {
        if (s_axk_sys_voic_stop) {
            printf("[AUDIO] stop sys voic index: %d\r\n", index);
            break;
        }
        const uint8_t *frame_data = p_data + 40 * i;
        int len = 40;
        /* 从末尾确定实际数据长度（跳过尾部零填充） */
        for (int j = 39; j >= 0; j--) {
            if (frame_data[j] != 0) {
                len = j + 1;
                break;
            }
        }
        if (len < 1) { len = 1; }
        if (len > 40) { len = 40; }

        static opus_int16 s_voic_pcm[BUFFER_SAMPLES];
        if (g_axk_decoder_mutex) xSemaphoreTake(g_axk_decoder_mutex, portMAX_DELAY);
        int decoded_size = 0;
        if (g_axk_opus_decoder) {
            decoded_size = opus_decode(g_axk_opus_decoder, frame_data, len,
                                       g_axk_output_buffer, BUFFER_SAMPLES, 0);
        }
        if (320 == decoded_size) {
            memcpy(s_voic_pcm, g_axk_output_buffer, BUFFER_SAMPLES * sizeof(opus_int16));
        }
        if (g_axk_decoder_mutex) xSemaphoreGive(g_axk_decoder_mutex);
        if (320 != decoded_size) {
            printf("[AUDIO] decode err: len=%d dec=%d, skip\r\n", len, decoded_size);
            continue;
        }
        uint8_t *audio_data = (uint8_t *)s_voic_pcm;
        axk_audio_pace_wait(&xLastWakeTime);
        axk_pal_audio_play(audio_data, 320 + 2);
        g_axk_audio_id++;
        axk_audio_pace_wait(&xLastWakeTime);
        axk_pal_audio_play(audio_data + 320, 320 + 2);
        g_axk_audio_id++;
    }
    printf("[AUDIO] play over\r\n");
    /* 唤醒提示音播完即关闭 [B]:[BEGIN] 丢弃窗口，避免用户紧随其后说出的
     * 首句被服务端丢弃 */
    if (!s_axk_sys_voic_stop && index == 1) {
        char end_buf[16];
        int end_len = axk_protocol_build_abort_end(end_buf, sizeof(end_buf));
        int end_rc = axk_client_ws_write_try(end_buf, end_len, false);
        if (end_rc < 0) {
            printf("[BAIDU-RTC] warn: [B]:[END] send failed rc=%d\r\n", end_rc);
        } else {
            printf("[BAIDU-RTC] sent [B]:[END] (wake beep done, close discard window)\r\n");
        }
    }
    s_axk_sys_voic_is_playing = 0;
    /* 只清自己这一条：播放收尾期间可能已排入下一条（如 OTA 22），
     * 无条件清 0 会把刚排入的提示音一起吞掉。 */
    if (g_axk_sys_voic_playing == (uint8_t)index) {
        g_axk_sys_voic_playing = 0;
    }
    s_axk_sys_voic_stop = 0;  /* 本次停止请求已消费，允许下一条提示音 */
    axk_task_delay_ms(10);}

/*===========================================================================
 * play_sys_voic — 带 ASR 使能控制的系统语音播放
 *===========================================================================*/
/* 测试音播报标记：play-tone 等命令路径置位，本次播报跳过 ASR 状态变更 */
static volatile uint8_t s_voice_skip_asr_ctrl = 0;

// 播放系统语音，并根据 ASR 使能开关进行控制。
void axk_audio_play_sys_voic(int index) {
    uint8_t skip_asr_ctrl = s_voice_skip_asr_ctrl;
    s_voice_skip_asr_ctrl = 0;  /* 一次播报消费一个标记 */
    if (!skip_asr_ctrl && 8 == index) {
        printf("[AUDIO] index=8, disable ASR\r\n");
        g_axk_enable_asr = 0;
    }
    axk_audio_play_sys_voic_with_pcm(index);
    if (!skip_asr_ctrl && (2 == index || 5 == index)) {
        printf("[AUDIO] index=%d, enable ASR\r\n", index);
        g_axk_enable_asr = 1;
    }
}

/*===========================================================================
 * axk_audio_set_sys_voic_index_ex — 设置语音提示索引（可选跳过 ASR 控制）
 *===========================================================================*/
/* OTA 独占期间仍允许播放的提示音：OTA 22/23/24 与恢复出厂 47~50。
 * 恢复出厂复用 OTA 独占，47（请先配网）与 50（恢复失败）必须能出声。 */
static bool axk_audio_is_ota_prompt(int index) {
    return index == AXK_OTA_VOICE_UPDATING ||
           index == AXK_OTA_VOICE_OK ||
           index == AXK_OTA_VOICE_FAIL ||
           index == AXK_FACTORY_VOICE_NEED_PROV ||
           index == AXK_FACTORY_VOICE_STARTING ||
           index == AXK_FACTORY_VOICE_DONE ||
           index == AXK_FACTORY_VOICE_FAIL;
}

/* 尝试排入系统语音：成功返回 1，被 OTA 独占门控丢弃返回 0。 */
static int axk_audio_try_queue_voic(int index, uint8_t skip_asr_ctrl) {
    if (s_axk_audio_ota_suspend && !axk_audio_is_ota_prompt(index)) {
        return 0;
    }
    while (0 != g_axk_sys_voic_playing) {
        axk_task_delay_ms(20);
    }
    s_voice_skip_asr_ctrl = skip_asr_ctrl;
    g_axk_sys_voic_playing = index;
    return 1;
}

// 设置语音提示音索引（可选跳过 ASR 控制），若正在播放则等待。
void axk_audio_set_sys_voic_index_ex(int index, uint8_t skip_asr_ctrl) {
    (void)axk_audio_try_queue_voic(index, skip_asr_ctrl);
}

// 尝试设置语音提示音索引：返回是否真正排入播放（0=被 OTA 门控丢弃）。
int axk_audio_try_set_sys_voic_index(int index) {
    return axk_audio_try_queue_voic(index, 0);
}

/* 停止当前系统语音提示：OTA 独占时打断上电/连接提示音。 */
void axk_audio_stop_sys_voic(void)
{
    uint8_t cur = g_axk_sys_voic_playing;

    s_axk_sys_voic_stop = 1;
    /* 停止期间若已排入新提示（如 OTA 22），不要把它清掉。 */
    if (g_axk_sys_voic_playing == cur) {
        g_axk_sys_voic_playing = 0;
    }
    while (s_axk_sys_voic_is_playing) {
        axk_task_delay_ms(10);
    }
    s_axk_sys_voic_stop = 0;
}

/* 系统提示音是否正在播放或已排队：配网扫描等占用主机的动作据此让路。 */
bool axk_audio_is_playing(void)
{
    return (s_axk_sys_voic_is_playing != 0) || (g_axk_sys_voic_playing != 0);
}

/* 设置 OTA 独占标志：普通提示音不再排队，22/23/24 仍允许。 */
void axk_audio_set_ota_suspend(uint8_t suspend)
{
    s_axk_audio_ota_suspend = suspend ? 1 : 0;
}

// 设置语音提示音索引（系统路径，带 ASR 控制），若正在播放则等待。
void axk_audio_set_sys_voic_index(int index) {
    axk_audio_set_sys_voic_index_ex(index, 0);
}

/*===========================================================================
 * 激活提示状态机
 *
 * 事件产生方（Wi-Fi/连接管理/会话任务）只置标志；真正的播放决策在
 * axk_audio_play_sys_task 里做，避免在 WebSocket/Wi-Fi 回调里阻塞。
 * 规则：
 *   - 首次联网：GOT_IP 后 1.5 s 仍未 READY 播 4；READY <1.5 s 跳过 4。
 *   - READY：首次开机播 28；重连且断线 >5 s 播 28；对话中静默。
 *   - 缺四元组：等待 20 s 仍缺播 29（每次失败只播一次）。
 *   - 连接失败：第 3 次连续失败播 7；成功 READY 清零。
 *   - License 失败：播 29，每次失败只播一次。
 *   - 用户开始对话：停止当前激活提示，唤醒提示音优先。
 *===========================================================================*/
#define AXK_PROMPT_IDX_CONNECTING  4
#define AXK_PROMPT_IDX_NET_RETRY   7
#define AXK_PROMPT_IDX_READY       28
#define AXK_PROMPT_IDX_FAIL        29

static volatile uint8_t s_prompt_got_ip;
static volatile uint8_t s_prompt_connecting;
static volatile uint8_t s_prompt_ready;
static volatile uint8_t s_prompt_conn_fail;
static volatile uint8_t s_prompt_license_fail;
static volatile uint8_t s_prompt_wait_param;
static volatile uint8_t s_prompt_disconnected;
static volatile uint8_t s_prompt_dialog_start;
static volatile uint8_t s_prompt_dialog_end;
static volatile uint8_t s_prompt_prov_enter;
static volatile uint8_t s_prompt_cancel;

static uint8_t  s_prompt_dialog_active;
static uint8_t  s_prompt_ready_once;
static uint8_t  s_prompt_4_pending;
static uint8_t  s_prompt_4_started;
static uint8_t  s_prompt_28_pending;
static uint8_t  s_prompt_29_pending;
static uint8_t  s_prompt_29_played;
static uint8_t  s_prompt_conn_fail_count;
static volatile uint8_t  s_prompt_wait_param_active;
static volatile uint32_t s_prompt_got_ip_tick;
static volatile uint32_t s_prompt_disconnect_tick;
static volatile uint32_t s_prompt_wait_param_tick;
static volatile uint32_t s_prompt_ready_tick;

static uint8_t axk_audio_prompt_is_activation(int index)
{
    return (index == AXK_PROMPT_IDX_CONNECTING ||
            index == AXK_PROMPT_IDX_NET_RETRY ||
            index == AXK_PROMPT_IDX_READY ||
            index == AXK_PROMPT_IDX_FAIL) ? 1 : 0;
}

/* 激活提示（4/28）是否正在播或已排队：配网收尾据此做到“先语音、后关页面”。 */
bool axk_audio_activation_prompt_active(void)
{
    return (g_axk_sys_voic_playing == AXK_PROMPT_IDX_CONNECTING ||
            g_axk_sys_voic_playing == AXK_PROMPT_IDX_READY) ? true : false;
}

void axk_audio_prompt_notify(axk_audio_prompt_event_t event)
{
    uint32_t now = axk_task_get_tick_ms();
    if (now == 0) {
        now = 1;
    }

    switch (event) {
    case AXK_AUDIO_PROMPT_GOT_IP:
        s_prompt_got_ip_tick = now;
        s_prompt_got_ip = 1;
        break;
    case AXK_AUDIO_PROMPT_CONNECTING:
        /* 开始建连：取消“缺参数”计时 */
        s_prompt_wait_param = 0;
        s_prompt_wait_param_active = 0;
        s_prompt_wait_param_tick = 0;
        s_prompt_connecting = 1;
        break;
    case AXK_AUDIO_PROMPT_READY:
        s_prompt_ready_tick = now;
        s_prompt_ready = 1;
        break;
    case AXK_AUDIO_PROMPT_CONN_FAIL:
        s_prompt_conn_fail = 1;
        break;
    case AXK_AUDIO_PROMPT_LICENSE_FAIL:
        s_prompt_license_fail = 1;
        break;
    case AXK_AUDIO_PROMPT_WAIT_PARAM:
        if (!s_prompt_wait_param_active) {
            s_prompt_wait_param_active = 1;
            s_prompt_wait_param_tick = now;
        }
        s_prompt_wait_param = 1;
        break;
    case AXK_AUDIO_PROMPT_DISCONNECTED:
        s_prompt_disconnect_tick = now;
        s_prompt_disconnected = 1;
        break;
    case AXK_AUDIO_PROMPT_DIALOG_START:
        s_prompt_dialog_start = 1;
        /* 唤醒优先：正在播的激活提示立即停止，让唤醒提示音先播 */
        if (axk_audio_prompt_is_activation(g_axk_sys_voic_playing)) {
            s_axk_sys_voic_stop = 1;
        }
        break;
    case AXK_AUDIO_PROMPT_DIALOG_END:
        s_prompt_dialog_end = 1;
        break;
    case AXK_AUDIO_PROMPT_PROV_ENTER:
        s_prompt_prov_enter = 1;
        break;
    case AXK_AUDIO_PROMPT_CANCEL:
        s_prompt_cancel = 1;
        if (axk_audio_prompt_is_activation(g_axk_sys_voic_playing)) {
            s_axk_sys_voic_stop = 1;
        }
        break;
    default:
        break;
    }
}

/* 播放任务空闲时由状态机直接置位；不调用会等待自身的阻塞接口。 */
static void axk_audio_prompt_play(int index)
{
    /* OTA 独占期间只放行 OTA/恢复出厂提示，4/7/28/29 不得抢音频通路。 */
    if (s_axk_audio_ota_suspend && !axk_audio_is_ota_prompt(index)) {
        return;
    }
    if (g_axk_sys_voic_playing != 0) {
        return;
    }
    if (!axk_audio_is_voic_available(index)) {
        return;
    }
    s_voice_skip_asr_ctrl = 1;
    g_axk_sys_voic_playing = (uint8_t)index;
}

static void axk_audio_prompt_poll(void)
{
    uint32_t now = axk_task_get_tick_ms();

    if (s_prompt_prov_enter) {
        s_prompt_prov_enter = 0;
        /* 配网是一次新的联网：重置首次联网与断连状态，保证配网后的
         * GOT_IP 按首次连接处理（播 4），READY 再播 28。 */
        s_prompt_ready_once = 0;
        s_prompt_disconnect_tick = 0;
        s_prompt_got_ip_tick = 0;
        s_prompt_4_pending = 0;
        s_prompt_4_started = 0;
        s_prompt_28_pending = 0;
        s_prompt_29_pending = 0;
        s_prompt_29_played = 0;
        s_prompt_wait_param_active = 0;
        s_prompt_wait_param_tick = 0;
        s_prompt_conn_fail_count = 0;
    }
    if (s_prompt_dialog_start) {
        s_prompt_dialog_start = 0;
        s_prompt_dialog_active = 1;
        s_prompt_4_pending = 0;
        s_prompt_4_started = 0;
        s_prompt_28_pending = 0;
        s_prompt_29_pending = 0;
        s_prompt_wait_param_active = 0;
        s_prompt_wait_param_tick = 0;
    }
    if (s_prompt_dialog_end) {
        s_prompt_dialog_end = 0;
        s_prompt_dialog_active = 0;
        s_prompt_4_pending = 0;
        s_prompt_4_started = 0;
        s_prompt_28_pending = 0;
        s_prompt_29_pending = 0;
    }
    if (s_prompt_cancel) {
        s_prompt_cancel = 0;
        s_prompt_4_pending = 0;
        s_prompt_4_started = 0;
        s_prompt_28_pending = 0;
        s_prompt_29_pending = 0;
        s_prompt_wait_param_active = 0;
        s_prompt_wait_param_tick = 0;
    }
    if (s_prompt_connecting) {
        s_prompt_connecting = 0;
        s_prompt_wait_param_active = 0;
        s_prompt_wait_param_tick = 0;
    }
    if (s_prompt_disconnected) {
        s_prompt_disconnected = 0;
        if (s_prompt_disconnect_tick == 0) {
            s_prompt_disconnect_tick = now ? now : 1;
        }
        s_prompt_4_pending = 0;
        s_prompt_28_pending = 0;
    }
    if (s_prompt_wait_param) {
        s_prompt_wait_param = 0;
        if (!s_prompt_wait_param_active) {
            s_prompt_wait_param_active = 1;
            s_prompt_wait_param_tick = now ? now : 1;
        }
    }
    if (s_prompt_got_ip) {
        s_prompt_got_ip = 0;
        if (s_prompt_got_ip_tick == 0) {
            s_prompt_got_ip_tick = now ? now : 1;
        }
        /* 断连事件比 GOT_IP 更晚：这次 GOT_IP 是旧的，不安排 4 */
        uint8_t stale_got_ip = (s_prompt_disconnect_tick != 0 &&
                                (int32_t)(s_prompt_disconnect_tick -
                                          s_prompt_got_ip_tick) > 0) ? 1 : 0;
        if (stale_got_ip) {
            s_prompt_4_pending = 0;
        } else {
            uint8_t reconnect = s_prompt_ready_once ? 1 : 0;
            uint8_t outage = (s_prompt_disconnect_tick != 0 &&
                              (int32_t)(s_prompt_got_ip_tick -
                                        s_prompt_disconnect_tick) >=
                                  AXK_PROMPT_RECONNECT_GUARD_MS) ? 1 : 0;
            s_prompt_4_started = 0;
            s_prompt_conn_fail_count = 0;
            s_prompt_29_played = 0;
            s_prompt_29_pending = 0;
            s_prompt_4_pending = (!s_prompt_dialog_active &&
                                  (!reconnect || outage)) ? 1 : 0;
        }
    }
    if (s_prompt_ready) {
        s_prompt_ready = 0;
        uint32_t ready_tick = s_prompt_ready_tick ? s_prompt_ready_tick : now;
        s_prompt_ready_tick = 0;
        uint8_t stale_ready = 0;

        /* 断连晚于 READY，或 READY 早于最近一次 GOT_IP：丢弃这次 READY */
        if (s_prompt_disconnect_tick != 0 &&
            (int32_t)(s_prompt_disconnect_tick - ready_tick) >= 0) {
            stale_ready = 1;
        }
        if (s_prompt_got_ip_tick != 0 &&
            (int32_t)(ready_tick - s_prompt_got_ip_tick) < 0) {
            stale_ready = 1;
        }

        if (!stale_ready) {
            uint8_t first = (s_prompt_ready_once == 0) ? 1 : 0;
            s_prompt_ready_once = 1;
            s_prompt_conn_fail_count = 0;
            s_prompt_29_played = 0;
            s_prompt_29_pending = 0;
            s_prompt_wait_param_active = 0;
            s_prompt_wait_param_tick = 0;

            if (!s_prompt_dialog_active &&
                (first || (s_prompt_disconnect_tick != 0 &&
                           (int32_t)(ready_tick - s_prompt_disconnect_tick) >=
                               AXK_PROMPT_RECONNECT_GUARD_MS))) {
                s_prompt_28_pending = 1;
            }
            /* READY 早于 1.5 s：跳过 4；晚于 1.5 s：4 先播，28 排在其后 */
            if (s_prompt_got_ip_tick != 0 &&
                (int32_t)(ready_tick - s_prompt_got_ip_tick) <
                    AXK_PROMPT_GOT_IP_DELAY_MS) {
                s_prompt_4_pending = 0;
                s_prompt_4_started = 1;
            }
            s_prompt_got_ip_tick = 0;
            s_prompt_disconnect_tick = 0;
        }
    }
    if (s_prompt_conn_fail) {
        s_prompt_conn_fail = 0;
        if (s_prompt_conn_fail_count < 255) {
            s_prompt_conn_fail_count++;
        }
        /* 云端连续失败改播 29，7 只由 Wi-Fi 链路层播。29 的文案是
         * “激活失败，请检查配置”，与云端失败不完全对应，暂按产品决定执行。 */
        if (s_prompt_conn_fail_count >= AXK_PROMPT_NET_FAIL_COUNT &&
            !s_prompt_29_played && !s_prompt_dialog_active) {
            s_prompt_29_played = 1;
            s_prompt_29_pending = 1;
        }
    }
    if (s_prompt_license_fail) {
        s_prompt_license_fail = 0;
        if (!s_prompt_29_played && !s_prompt_dialog_active) {
            s_prompt_29_played = 1;
            s_prompt_29_pending = 1;
        }
    }

    if (s_prompt_dialog_active) {
        return;
    }

    /* 4 号：GOT_IP 后 1.5 s 仍未就绪才播 */
    if (s_prompt_4_pending && !s_prompt_4_started &&
        s_prompt_got_ip_tick != 0 &&
        (now - s_prompt_got_ip_tick) >= AXK_PROMPT_GOT_IP_DELAY_MS) {
        s_prompt_4_started = 1;
        s_prompt_4_pending = 0;
        axk_audio_prompt_play(AXK_PROMPT_IDX_CONNECTING);
        return;
    }

    /* 缺四元组 20 s 仍缺：播 29，一次失败只播一次 */
    if (s_prompt_wait_param_active && !s_prompt_29_played &&
        (now - s_prompt_wait_param_tick) >= AXK_PROMPT_WAIT_PARAM_MS) {
        s_prompt_29_played = 1;
        s_prompt_29_pending = 0;
        axk_audio_prompt_play(AXK_PROMPT_IDX_FAIL);
        return;
    }

    if (s_prompt_29_pending) {
        s_prompt_29_pending = 0;
        axk_audio_prompt_play(AXK_PROMPT_IDX_FAIL);
        return;
    }
    if (s_prompt_28_pending) {
        s_prompt_28_pending = 0;
        axk_audio_prompt_play(AXK_PROMPT_IDX_READY);
        return;
    }
}

/*===========================================================================
 * axk_audio_play_sys_task — 系统语音播放任务（轮询式）
 * 仅保留百度 RTC 通路：轮询 g_axk_sys_voic_playing，调用 axk_audio_play_sys_voic()
 *===========================================================================*/
// 系统语音提示音轮询任务。
void axk_audio_play_sys_task(void *param) {
    (void)param;
    TickType_t xLastWakeTime = xTaskGetTickCount();

    while (1) {
        vTaskDelayUntil(&xLastWakeTime, pdMS_TO_TICKS(10));
        if (g_axk_sys_voic_playing) {
            axk_audio_play_sys_voic(g_axk_sys_voic_playing);
        } else {
            /* 音量先于下一句回复生效：当前音频（系统提示/云端 TTS）结束后
             * 先应用暂存音量，再播回复，用户能在回复里听到新音量。 */
            if (s_axk_volume_request_valid && !axk_client_is_tts_active()) {
                uint8_t level = s_axk_volume_request;
                s_axk_volume_request_valid = 0;
                axk_pal_audio_set_volume(AXK_VB(level));
            }
            if (s_axk_voic_request != 0) {
                uint8_t index = s_axk_voic_request;
                s_axk_voic_request = 0;
                /* 异步请求同样受 OTA 门控：OTA 期间不播联网/激活类提示。 */
                if ((!s_axk_audio_ota_suspend || axk_audio_is_ota_prompt(index)) &&
                    axk_audio_is_voic_available(index)) {
                    s_voice_skip_asr_ctrl = 1;
                    g_axk_sys_voic_playing = index;
                }
            } else if (!s_axk_volume_request_valid) {
                axk_audio_prompt_poll();
            }
        }
    }
}
