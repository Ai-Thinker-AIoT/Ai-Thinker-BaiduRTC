/**
 * @file    axk_rtc_client.h
 * @brief   百度 RTC WebSocket 客户端，含音频流水线与事件回调。
 * @author  Master-Yang
 * @date    2026-07-21
 * @version 1.0.0
 */

#ifndef AXK_RTC_CLIENT_H
#define AXK_RTC_CLIENT_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "axk_rtc_protocol.h"

#ifdef __cplusplus
extern "C" {
#endif

/*===========================================================================
 * 客户端 API
 *===========================================================================*/

/**
 * @brief 初始化百度 RTC 客户端。
 *        复位下行环形缓冲，创建子协议回调、WS 写互斥锁与 TTS 延迟定时器。
 * @return 成功返回 0，失败返回 <0。
 * @retval  0 成功。
 * @retval -1 错误。
 * @note    必须在调用任何其他客户端 API 函数之前调用。
 * @see     axk_client_deinit()
 */
int axk_client_init(void);

/**
 * @brief 释放百度 RTC 客户端资源。
 * @return     N/A
 * @retval     N/A
 * @note       停止播放任务、释放子协议与 WS 互斥锁、删除 TTS 延迟定时器。
 *             编解码器由集成方持有，不在本函数释放。
 * @see        axk_client_init()
 */
void axk_client_deinit(void);

/**
 * @brief 检查客户端是否已初始化（互斥锁/WS 状态有效）。
 * @return     已初始化返回 true，否则返回 false。
 * @retval     true  客户端资源（互斥锁/WS）有效。
 * @retval     false 客户端已反初始化；请勿使用 WS API。
 * @see        axk_client_init(), axk_client_deinit()
 */
bool axk_client_is_initialized(void);

/**
 * @brief 检查云端音乐当前是否正在播放。
 * @return     云端音乐流处于活跃状态返回 true，否则返回 false。
 * @retval     true  服务端音乐播放中（已收到 REMOTE_PLAYER_BEGIN，尚未收到 END）。
 * @retval     false 没有云端音乐在播放。
 * @note       唤醒词中断路径据此决定是否向服务器发送 REMOTE_PLAYER STOP 命令。
 * @see        axk_client_set_music_active()
 */
bool axk_client_is_music_active(void);

/**
 * @brief 检查音乐切换是否处于挂起状态（TTS 导读未播完，音乐已 defer）。
 * @return     音乐切换挂起返回 true，否则返回 false。
 * @retval     true  音乐已延迟，等待 TTS 播完后再切换。
 * @retval     false 没有挂起的音乐切换。
 * @note       用于上行恢复时判断当前是否仍在等待语音播完。
 */
bool axk_client_is_music_pending(void);

/**
 * @brief 检查云端音乐是否已预告（已收到 PLAY_AUDIO）。
 * @return     音乐即将开始返回 true，否则返回 false。
 * @retval     true  服务器已发送 PLAY_AUDIO_CONTENT，预计很快收到 REMOTE_PLAYER_BEGIN。
 * @retval     false 没有挂起的音乐预告。
 * @note       音乐预告期上行保持关闭，防止导读 TTS end 与音乐 begin 之间的窗口期被打断。
 */
bool axk_client_is_music_announced(void);

/**
 * @brief 连接百度 RTC 服务器。
 *        构建 URL、发起 WebSocket 连接、等待 License 校验并进入 READY 状态。
 * @param[in]  cfg   连接配置（appid/ak/sk/license）。
 * @param[in]  mac   设备 MAC 地址字符串（用作 devId/uId）。
 * @return 成功返回 0，失败返回 <0。
 * @retval  0 成功。
 * @retval -1 错误。
 * @note    阻塞直至 License 认证完成或失败。
 * @see     axk_client_disconnect(), axk_rtc_config_t
 */
int axk_client_connect(const axk_rtc_config_t *cfg, const char *mac);

/**
 * @brief 断开与百度 RTC 服务器的连接。
 * @return     N/A
 * @retval     N/A
 * @note       关闭 WebSocket 连接并重置内部状态。
 * @see        axk_client_connect()
 */
void axk_client_disconnect(void);

/**
 * @brief 注册事件回调。
 * @param[in]  callbacks  回调结构体指针。
 * @return     N/A
 * @retval     N/A
 * @note       必须在调用 axk_client_connect() 之前设置回调。
 * @see        axk_rtc_event_callbacks_t, axk_client_connect()
 */
void axk_client_set_callbacks(const axk_rtc_event_callbacks_t *callbacks);

/**
 * @brief [F]: 原始功能调用回调；应用层解析并自行回执。
 * @param[in]  fc_json  [F]: 后的 JSON 文本（不保证 NUL 结尾）
 * @param[in]  len      文本长度
 * @return true 应用已处理（核心层不再走内置 adjust_volume/灯光分支）；
 *         false 未处理，核心层继续内置逻辑。
 * @note 回调运行在 WebSocket 读任务上下文，禁止阻塞；回执用
 *       axk_client_ws_write()/axk_client_ws_write_try() 原样发送 [F]: JSON。
 */
typedef bool (*axk_rtc_fc_handler_t)(const char *fc_json, size_t len);

/**
 * @brief 注册 [F]: 原始功能调用回调。
 * @param[in]  handler  回调；NULL 表示注销。
 * @note 必须在 axk_client_init() 之后、连接就绪前设置；重复设置覆盖旧值。
 */
void axk_client_set_fc_handler(axk_rtc_fc_handler_t handler);

/**
 * @brief 获取当前连接状态。
 * @return     当前连接状态。
 * @retval     AXK_RTC_STATE_READY       就绪，可进行对话。
 * @retval     AXK_RTC_STATE_DISCONNECTED 未连接。
 * @retval     AXK_RTC_STATE_CONNECTING   正在连接中。
 * @note       线程安全，返回缓存的状态值。
 * @see        axk_rtc_state_t, axk_client_connect()
 */
axk_rtc_state_t axk_client_get_state(void);

/*===========================================================================
 * 音频流水线 API
 *===========================================================================*/

/**
 * @brief 按固定帧长发送上行音频（AXK_RTC_AUDIO_FRAME_SIZE 字节，二进制帧）。
 *        仅在已连接 READY 且上行发送已启用时发送；发送锁最多等待 1000 ms。
 * @param[in]  pcm_data  音频数据缓冲区，长度须为 AXK_RTC_AUDIO_FRAME_SIZE。
 * @return     N/A
 * @retval     N/A
 * @note       固定帧长的二进制上行入口；当前主路径为 axk_client_send_opus()
 *             （Opus 直通）。
 * @see        axk_client_recv_audio(), axk_client_send_opus()
 */
void axk_client_send_audio(const uint8_t *pcm_data);

/**
 * @brief 发送上行 Opus 音频（ac=opus 模式，约 40B/帧）。
 * @param[in]  opus_data  Opus 编码的音频数据缓冲区。
 * @param[in]  len        数据长度（字节）。
 * @return     N/A
 * @retval     N/A
 * @note       非阻塞：发送锁被占用时丢弃本帧并计入上行丢帧统计。
 *             同样要求 READY 状态且上行发送已启用。
 * @see        axk_client_send_audio()
 */
void axk_client_send_opus(const uint8_t *opus_data, size_t len);

/**
 * @brief 下行音频递交接口（ABI 兼容桩函数，当前不处理数据）。
 *        下行音频在 WebSocket 消息回调内直接 Opus 解码后写入环形缓冲，
 *        再由 axk_client_play_task() 消费。
 * @param[in]  pcm_data  PCM 数据缓冲区（未使用）。
 * @param[in]  len       数据长度（未使用）。
 * @return     N/A
 * @retval     N/A
 * @note       保留仅为兼容既有调用方；新代码不要依赖此函数传递音频。
 * @see        axk_client_send_audio(), axk_client_play_task()
 */
void axk_client_recv_audio(const uint8_t *pcm_data, size_t len);

/**
 * @brief 检查播放队列是否还有待处理数据。
 * @return     有音频数据排队返回 true，否则返回 false。
 * @retval     true   有待播放的音频数据。
 * @retval     false  队列中没有音频数据。
 * @note       用于决定是否保持播放任务活跃。
 * @see        axk_client_flush_audio(), axk_client_play_task()
 */
bool axk_client_has_audio(void);

/**
 * @brief 清空下行播放缓冲区（用于打断场景）。
 * @return     N/A
 * @retval     N/A
 * @note       立即清空环形缓冲并复位 TTS/音乐状态；播放任务在下一个周期
 *             补一帧静音，避免残留数据跨场景播放。
 * @see        axk_client_has_audio(), axk_client_send_abort()
 */
void axk_client_flush_audio(void);

/**
 * @brief 设置音乐流活跃状态。
 * @return     N/A
 * @retval     N/A
 * @note       中断路径显式重置音乐状态，使下行门控在唤醒词中断后丢弃残留的音乐帧。
 * @see        axk_client_flush_audio()
 */
void axk_client_set_music_active(bool active);

/**
 * @brief 丢弃待处理的 TTS 数据。
 * @return     N/A
 * @retval     N/A
 * @note       置 TTS 丢弃模式并清空环形缓冲；此后到达的 TTS 帧在入口丢弃。
 * @see        axk_client_discard_tts_reset()
 */
void axk_client_discard_tts(void);

/**
 * @brief 取消 TTS 丢弃模式。
 * @return     N/A
 * @retval     N/A
 * @note       仅清除丢弃标志，不补播已丢弃的数据。
 * @see        axk_client_discard_tts()
 */
void axk_client_discard_tts_reset(void);

/**
 * @brief 查询 TTS 当前是否正在播放。
 * @return TTS 正在播放返回 true。
 * @retval  true   TTS 播放中。
 * @retval  false  TTS 空闲或已暂停。
 * @note    用于协调 ASR 与 TTS 播放。
 * @see     axk_client_discard_tts()
 */
bool axk_client_is_tts_active(void);

/**
 * @brief 复位 PCM 累积计数器。
 *        当前上行固定为 Opus 直通（ac=opus），无需累积 PCM，本函数为空实现。
 * @return     N/A
 * @retval     N/A
 * @note       保留以兼容既有会话流程的调用点。
 * @see        axk_client_send_audio()
 */
void axk_client_reset_pcm_acc(void);

/**
 * @brief 清除 interrupt_pending 标志。
 * @return     N/A
 * @retval     N/A
 * @note       中断处理完成后调用，以允许新的中断。
 * @see        axk_client_send_abort()
 */
void axk_client_clear_interrupt_pending(void);

/**
 * @brief 检查上行音频发送是否已启用。
 * @return     上行音频已启用返回 true，否则返回 false。
 * @retval     true   上行音频发送中。
 * @retval     false  上行音频发送已暂停。
 * @note       反映由 axk_client_set_sending_audio() 设置的发送标志。
 * @see        axk_client_set_sending_audio()
 */
bool axk_client_is_sending_audio(void);

/**
 * @brief 启用或禁用上行音频发送。
 * @param[in]  enable  true 启用，false 禁用。
 * @return     N/A
 * @retval     N/A
 * @note       用于暂停/恢复向服务器发送麦克风音频流。
 * @see        axk_client_is_sending_audio()
 */
void axk_client_set_sending_audio(bool enable);

/**
 * @brief  会话退出期间锁住上行，禁止任何路径重新打开麦克风。
 * @param[in]  suppressed  true=锁住；false=恢复。
 * @return     N/A
 * @retval     N/A
 * @note       退出语音的 2 秒窗口和迟到的 TTS_END 仍会调用
 *             axk_client_set_sending_audio(true)；该锁保证这些路径不生效。
 *             会话启动时由 app 清 false。
 */
void axk_client_set_uplink_suppressed(bool suppressed);

/*===========================================================================
 * 文本消息 API
 *===========================================================================*/

/**
 * @brief 向百度 AI 发送文本查询。
 * @param[in]  text  UTF-8 文本字符串。
 * @return     N/A
 * @retval     N/A
 * @note       通过 WebSocket 发送以 [T]: 为前缀的文本查询；响应通过回调到达。
 * @see        axk_client_send_tts(), axk_protocol_build_text_query()
 */
void axk_client_send_text(const char *text);

/**
 * @brief 发送 TTS 直接播放请求。
 * @param[in]  text  UTF-8 文本字符串。
 * @return     N/A
 * @retval     N/A
 * @note       发送以 [TTS]: 为前缀的消息；服务器直接返回 TTS 音频。
 * @see        axk_client_send_text()
 */
void axk_client_send_tts(const char *text);

/**
 * @brief 发送中止（打断）命令。
 * @return     N/A
 * @retval     N/A
 * @note       打断正在进行的 TTS 播放或 ASR 处理。
 * @see        axk_client_clear_interrupt_pending(), axk_protocol_build_abort()
 */
void axk_client_send_abort(void);

/**
 * @brief WebSocket 写（底层接口，供协议层使用）。
 * @param[in]  data      待写入的数据。
 * @param[in]  len       数据长度。
 * @param[in]  is_binary 二进制帧传 true，文本帧传 false。
 * @return 成功返回 0，失败返回 <0。
 * @retval  0 成功。
 * @retval -1 错误。
 * @note    阻塞直至写入完成或超时；通过互斥锁保证线程安全。
 * @see     axk_client_ws_write_try()
 */
int axk_client_ws_write(const char *data, size_t len, bool is_binary);

/**
 * @brief WebSocket 写尝试（非阻塞，锁被占用时直接跳过）。
 * @param[in]  data      待写入的数据。
 * @param[in]  len       数据长度。
 * @param[in]  is_binary 二进制帧传 true，文本帧传 false。
 * @return 成功返回写入字节数（>0），失败返回 <0。
 * @retval  >0  写入的字节数。
 * @retval  -1  写互斥锁句柄为 NULL。
 * @retval  -2  写互斥锁忙（锁竞争，稍后重试）。
 * @retval  -3  WebSocket 未处于 OPEN 状态。
 * @retval  -4  WebSocket 写入失败。
 * @note    非阻塞；若写互斥锁已被占用则立即返回。
 *          成功返回字节数（>0）；失败返回负数，调用方据此判断返回值 < 0。
 * @see     axk_client_ws_write()
 */
int axk_client_ws_write_try(const char *data, size_t len, bool is_binary);

/**
 * @brief WebSocket 读（由读任务循环调用）。
 * @return 读取的字节数，<=0 表示无数据或错误。
 * @retval  >0  读取的字节数。
 * @retval   0  连接已关闭。
 * @retval  -1  错误。
 * @note    以配置的读超时阻塞；在 FreeRTOS 读任务中调用。
 * @see     axk_client_ws_write()
 */
int axk_client_ws_read(void);

/**
 * @brief 查询发送通道是否已连续受阻到判定为不可用。
 * @return 是否判定发送通道不可用。
 * @retval true  连续写失败或受阻时长达到判定阈值，当前连接已无法承载数据。
 * @retval false 发送通道仍可用。
 * @note    仅做判断，不改变连接状态；由连接管理方按既有顺序停止读任务、
 *          关闭套接字并重连，避免在持锁的写路径中直接关闭连接。
 * @see     axk_client_ws_write_try()
 */
bool axk_client_tx_stalled(void);

/**
 * @brief 查询心跳是否已超出应答时限（链路静默失效）。
 * @return 是否判定心跳丢失。
 * @retval true  已发出心跳且超过应答时限仍无回应，当前连接已不可用。
 * @retval false 无待应答心跳，或应答已到达。
 * @note    仅做判断，不改变连接状态；由连接管理方按既有顺序停止读任务、
 *          关闭套接字并重连。
 * @see     axk_client_send_heartbeat()
 */
bool axk_client_heartbeat_lost(void);

/**
 * @brief 查询最近一次心跳往返时长。
 * @return 往返时长（毫秒）。
 * @retval >=0  最近一次心跳的往返时长。
 * @retval  -1  尚无有效心跳往返数据。
 * @note    用于链路质量观测（对比不同接入点的时延表现）。
 * @see     axk_client_send_heartbeat()
 */
int axk_client_get_link_rtt_ms(void);

/**
 * @brief 查询播放欠载累计次数。
 * @return 累计次数。
 * @note    统计"服务端数据尚未播完即断流"的次数：缓冲排空超过 30ms 且未收到
 *          播放结束标志。正常结束时的排空不计入。
 * @see     axk_client_get_uplink_drop_count()
 */
uint32_t axk_client_get_play_underrun_count(void);

/**
 * @brief 查询上行丢帧累计次数。
 * @return 累计次数。
 * @note    统计上行音频帧因发送锁被占用或写出失败而未发送的次数；非就绪状态
 *          下的正常门控不计入。
 * @see     axk_client_get_play_underrun_count()
 */
uint32_t axk_client_get_uplink_drop_count(void);

/**
 * @brief 获取当前 WebSocket 文件描述符（用于关闭连接）。
 * @return fd 值，无连接时返回 -1。
 * @retval  >=0  有效的套接字文件描述符。
 * @retval   -1  无活动连接。
 * @note    可用于外部 select/poll 监控。
 * @see     axk_client_connect()
 */
int axk_client_get_fd(void);

/**
 * @brief 发送 WebSocket PING 帧用于保活。
 * @return     N/A
 * @retval     N/A
 * @note       周期性发送以维持连接；发送时机由调用方控制。
 * @see        axk_client_connect()
 */
void axk_client_send_heartbeat(void);

/*===========================================================================
 * 下行播放任务
 *===========================================================================*/

/**
 * @brief 百度 RTC 下行音频播放任务。
 *        持续出队 PCM 数据并分块写入语音器件。
 * @param[in]  param  未使用。
 * @return     N/A
 * @retval     N/A
 * @note       作为独立的 FreeRTOS 任务运行；以 10 ms 节拍消费，无数据时
 *             填充静音半帧。
 * @see        axk_client_recv_audio(), axk_client_has_audio()
 */
void axk_client_play_task(void *param);

/**
 * @brief 通知内部播放任务退出主循环。
 * @return     N/A
 * @note       置内部运行标志为 false，使播放任务退出 while 循环。
 *             必须在删除播放任务句柄 / xTaskNotifyGive 之前调用。
 */
void axk_client_stop_play(void);

/**
 * @brief  查询内部播放任务是否仍在运行。
 * @return true 表示播放任务还没退出其主循环。
 * @note   会话退出尾等待播放任务收尾时用它判据：任务句柄只由会话任务在退出路径上清空，
 *         以句柄判"是否已停"必然空等满超时；本标志由播放任务在主循环条件里读取，
 *         调用 axk_client_stop_play() 后它会在一个循环周期内变为 false。
 */
bool axk_client_play_is_running(void);

#ifdef __cplusplus
}
#endif

#endif /* AXK_RTC_CLIENT_H */
