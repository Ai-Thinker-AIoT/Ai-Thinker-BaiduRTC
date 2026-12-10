/**
 * @file    axk_rtc_main.h
 * @brief   百度 RTC 主任务 — 对外接口
 */

#ifndef AXK_RTC_MAIN_H
#define AXK_RTC_MAIN_H

#include <stdbool.h>
#include <stddef.h>   /* size_t */
#include <stdint.h>   /* uint32_t */

#ifdef __cplusplus
extern "C" {
#endif

/** @brief 启动百度 RTC 主会话任务。
 *
 *  @param[in]  N/A  无参数。
 *  @return     返回启动结果。
 *  @retval     0    会话任务启动成功。
 *  @retval     AXK_RTC_START_DEFERRED  退出冷却中，唤醒已挂起，稍后自动重试。
 *  @retval     -1   配网(BLUFI)模式或会话退出清理中，拒绝启动。
 *  @retval     -2   创建会话任务失败。
 *  @note       需先完成 WiFi 连接并配置好 RTC 参数；会话已运行时会转为打断而非重启。
 *  @see        axk_rtc_stop, axk_rtc_interrupt
 */
#define AXK_RTC_START_DEFERRED 1
int axk_rtc_start(void);

/** @brief 创建音频上行队列与发送任务。
 *
 *  @param[in]  N/A  无参数。
 *  @return     返回创建结果。
 *  @retval     0    创建成功或已创建。
 *  @retval     -1   队列创建失败。
 *  @retval     -2   发送任务创建失败。
 *  @note       在 axk_rtc_hw_init 中调用一次，位于 UART 读取任务创建之前。
 */
int axk_rtc_uplink_init(void);

/** @brief 停止百度 RTC 主会话任务。
 *
 *  @param[in]  N/A  无参数。
 *  @return     N/A  无返回值。
 *  @retval     N/A  无返回值。
 *  @note       仅置退出标志，由主任务循环自行退出清理。
 *  @see        axk_rtc_start
 */
void axk_rtc_stop(void);

/** @brief 标记一次本地用户交互，重置会话空闲计时。
 *
 *  @note   离线命令（7014 词条）不经过云端 ASR，需显式调用本接口顺延 20 秒
 *          会话窗口，避免用户连续说离线指令时设备提前“退下了”。
 */
void axk_rtc_note_user_activity(void);

/** @brief 打断当前活跃的百度 RTC 会话。
 *
 *  @param[in]  N/A  无参数。
 *  @return     返回打断处理结果。
 *  @retval     0    打断指令处理完成。
 *  @note       活跃对话中检测到唤醒词时调用，仅打断不重启会话；发送远程播放器 STOP 与打断信号。
 *  @see        axk_rtc_start
 */
int axk_rtc_interrupt(void);

/** @brief 抑制云端对离线设备命令的回复。
 *
 *  @param[in]  window_ms  抑制窗口，毫秒；0 使用 AXK_CLOUD_REPLY_SUPPRESS_MS。
 *  @return     返回抑制结果。
 *  @retval     0    已抑制云端回复。
 *  @retval     -1   云端正在说话、未就绪或指令发送失败。
 *  @note       仅在云端 TTS 空闲时调用；发送 [B]:[BEGIN]:<window> 让服务端丢弃本句回复，
 *              本地短时丢弃 TTS，窗口结束发 [B]:[END] 并恢复。唤醒词仍是唯一允许
 *              打断云端语音的入口；云端 TTS 播放中调用方应直接忽略离线命令。
 *  @see        axk_rtc_interrupt
 */
int axk_rtc_suppress_cloud_reply(uint32_t window_ms);

/** @brief 只抑制服务端回复，不在本地丢弃 TTS。
 *
 *  @param[in]  window_ms  抑制窗口，毫秒；0 使用 AXK_CLOUD_REPLY_SUPPRESS_MS。
 *  @return     返回抑制结果；0 成功，-1 失败。
 *  @note       用于“本地立即播报动态追问/回复”的场景：发送 [B]:[BEGIN]:<window>
 *              让服务端丢弃本回合回复，但本地仍可正常播放随后的 [TTS]。
 *              普通离线命令请用 axk_rtc_suppress_cloud_reply()。
 */
int axk_rtc_suppress_cloud_reply_server_only(uint32_t window_ms);

/** @brief A2 本地先手：7014 命中后接管本回合语音。
 *
 *  @param[in]  abort_ms    丢用户上行的短窗口，0 使用 AXK_VC_LOCAL_ABORT_MS。
 *  @param[in]  discard_ms  本地丢云端 TTS 的兜底窗口，0 使用 AXK_VC_LOCAL_DISCARD_MS。
 *  @return     0 成功；-1 未就绪、云端 TTS 正在播放或发送失败。
 *  @note       发送 [B]: 与 [B]:[BEGIN]:<abort_ms>，本地丢弃云端 TTS；abort_ms
 *              到点后立即发 [B]:[END]，避免误伤下一句。只应在云端 TTS 空闲时调用；
 *              云端 TTS 播放中仍只允许唤醒词打断。
 */
int axk_rtc_local_turn_begin(uint32_t abort_ms, uint32_t discard_ms);

/** @brief A2 本地先手：本地提示音已入队，立即结束 [B]:[BEGIN] 丢弃窗口。
 *
 *  @note 与 turn_begin 的 abort_ms 定时器二选一：提示音开始后立即发
 *        [B]:[END]，让紧接的下一句查询不被继续丢弃。
 */
void axk_rtc_local_abort_end(void);

/** @brief A2 本地先手：结束本地回合，恢复云端 TTS 接收。
 *
 *  @note 由下一句 ASR final 或兜底定时器调用；不影响 [B]:[END] 的独立计时。
 */
void axk_rtc_local_turn_end(void);

/** @brief 查询百度 RTC 主会话是否正在运行。
 *
 *  @param[in]  N/A  无参数。
 *  @return     返回运行状态。
 *  @retval     true    会话任务已创建运行。
 *  @retval     false   会话任务未运行。
 *  @note       以主任务句柄是否为空判断。
 *  @see        axk_rtc_start
 */
bool axk_rtc_is_running(void);

/** @brief 查询 RTC 会话是否处于退出清理中。
 *
 *  @param[in]  N/A  无参数。
 *  @return     返回退出状态。
 *  @retval     true    正在退出清理中。
 *  @retval     false   未处于退出状态。
 *  @note       退出进行中，抑制唤醒词防死锁；调用方应在退出期间延迟创建新会话。
 *  @see        axk_rtc_stop
 */
bool axk_rtc_is_exiting(void);

/** @brief 标记"本次会话退出因进入配网"，使退出时不播退下语音。
 *
 *  @param[in]  N/A  无参数。
 *  @return     N/A  无返回值。
 *  @note       必须在 axk_rtc_stop() 之前调用：退出路径随即读该标志，晚置无效。
 *              配网提示音要紧接会话退出播放；插一段 2 秒的"我退下了"会让用户以为
 *              设备先退出、过一会儿才进配网。标志在下一次会话启动时自动清除。
 *  @see        axk_rtc_stop, axk_prov_enter
 */
void axk_rtc_prov_exit(void);

/** @brief 通知 RTC 连接管理 WiFi 已就绪。
 *
 *  @param[in]  N/A  无参数。
 *  @return     N/A  无返回值。
 *  @retval     N/A  无返回值。
 *  @note       WiFi 就绪通知，触发连接管理 task 建立 WS 连接。
 *  @see        axk_rtc_wifi_lost, axk_rtc_is_connected
 */
void axk_rtc_wifi_ready(void);

/** @brief 通知 RTC 连接管理 WiFi 已断开。
 *
 *  @param[in]  N/A  无参数。
 *  @return     N/A  无返回值。
 *  @retval     N/A  无返回值。
 *  @note       WiFi 断开通知，清除就绪与连接标志并唤醒连接管理任务收尾。
 *  @see        axk_rtc_wifi_ready
 */
void axk_rtc_wifi_lost(void);

/** @brief 查询 WS 连接是否已建立。
 *
 *  @param[in]  N/A  无参数。
 *  @return     返回连接状态。
 *  @retval     true    WS 连接已建立。
 *  @retval     false   WS 连接未建立。
 *  @note       检查 WS 连接是否已建立，由连接管理 task 建连后置位。
 *  @see        axk_rtc_wifi_ready
 */
bool axk_rtc_is_connected(void);

/* 方式一: 实例参数管理 (AT命令 / 小程序接口) */
#if !BRTC_USE_METHOD_2
/** @brief 设置百度 RTC 方式一实例参数。
 *
 *  @param[in]  instance_id  实例 ID 字符串。
 *  @param[in]  token        访问令牌字符串。
 *  @return     返回操作状态。
 *  @retval     0    设置成功并触发重连。
 *  @note       仅供方式一(AT 命令/小程序接口)使用；写入 EasyFlash 并更新本地配置，清除参数失效标记。
 *  @see        axk_rtc_get_instance, axk_rtc_is_params_failed
 */
int  axk_rtc_set_instance(const char *instance_id, const char *token);

/** @brief 读取百度 RTC 方式一实例参数。
 *
 *  @param[out] id_out    实例 ID 输出缓冲。
 *  @param[in]  id_size   实例 ID 缓冲大小。
 *  @param[out] tok_out   令牌输出缓冲。
 *  @param[in]  tok_size  令牌缓冲大小。
 *  @return     返回读取结果。
 *  @retval     0    已配置。
 *  @retval     1    未配置(为空)。
 *  @note       优先读取内存缓存，为空时回退到 EasyFlash。
 *  @see        axk_rtc_set_instance
 */
int  axk_rtc_get_instance(char *id_out, size_t id_size,
                            char *tok_out, size_t tok_size);
#endif

/** @brief 查询当前缓存的实例参数是否已失效。
 *
 *  @param[in]  N/A  无参数。
 *  @return     返回参数有效性。
 *  @retval     true    参数已失效，等待新参数。
 *  @retval     false   参数有效或未验证。
 *  @note       当前缓存参数是否已失效。
 *  @see        axk_rtc_set_instance
 */
bool axk_rtc_is_params_failed(void);

/* 加密存储接口 */
/** @brief 加密保存数据到 EasyFlash。
 *
 *  @param[in]  ef_key     EasyFlash 存储键名。
 *  @param[in]  plaintext  待保存的明文内容。
 *  @return     N/A  无返回值。
 *  @retval     N/A  无返回值。
 *  @note       明文经 AES-256 加密后写入 EasyFlash；需先完成密钥派生。
 *  @see        axk_crypto_load_encrypted, axk_crypto_derive_key_impl
 */
void axk_crypto_save_encrypted(const char *ef_key, const char *plaintext);

/** @brief 从 EasyFlash 解密读取数据。
 *
 *  @param[in]  ef_key     EasyFlash 存储键名。
 *  @param[out] out        明文输出缓冲。
 *  @param[in]  out_size   输出缓冲大小。
 *  @return     N/A  无返回值。
 *  @retval     N/A  无返回值。
 *  @note       从 EasyFlash 读取密文并 AES-256 解密后写入 out。
 *  @see        axk_crypto_save_encrypted, axk_crypto_derive_key_impl
 */
void axk_crypto_load_encrypted(const char *ef_key, char *out, size_t out_size);

/** @brief 提前初始化加密密钥。
 *
 *  @param[in]  N/A  无参数。
 *  @return     N/A  无返回值。
 *  @retval     N/A  无返回值。
 *  @note       从 MAC 派生 AES-256 密钥；开机打印与 AT 指令任意时刻写入前调用，幂等可重复调用。
 *  @see        axk_crypto_save_encrypted, axk_crypto_load_encrypted
 */
void axk_rtc_crypto_key_init(void);

/** @brief 查询连接参数(appid/license/ak/sk)是否已全部配置。
 *
 *  @param[in]  N/A  无参数。
 *  @return     返回参数配置状态。
 *  @retval     true    四项参数均已配置。
 *  @retval     false   存在未配置项。
 *  @note       用于开机横幅 Auth/Open 显示，语义与 brtc-config-get 一致。
 *  @see        axk_crypto_load_encrypted
 */
bool axk_rtc_is_auth_configured(void);

/* 通知连接管理任务重试连接 */
/** @brief 通知连接管理任务重试连接。
 *
 *  @param[in]  N/A  无参数。
 *  @return     N/A  无返回值。
 *  @retval     N/A  无返回值。
 *  @note       通过任务通知唤醒连接管理任务立即重试。
 *  @see        axk_rtc_wifi_ready
 */
void axk_rtc_notify_reconnect(void);

#ifdef __cplusplus
}
#endif /* AXK_RTC_MAIN_H */
#endif /* AXK_RTC_MAIN_H */
