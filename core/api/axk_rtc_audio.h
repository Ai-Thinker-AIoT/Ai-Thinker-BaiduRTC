/**
 * @file    axk_rtc_audio.h
 * @brief   百度 RTC 系统语音提示播报。
 * @author  Master-Yang
 * @date    2026-07-21
 * @version 1.0.0
 */

#ifndef AXK_RTC_AUDIO_H
#define AXK_RTC_AUDIO_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief 系统语音提示播放状态标志。
 *
 *  @note       播放期间保存待播索引（非 0），播放完成后清 0；用于 ASR 互斥。
 *  @see        axk_audio_play_sys_voic()
 */
extern uint8_t g_axk_sys_voic_playing;

/** @brief 系统语音索引入口（ABI：预编译库调用，勿改名）。
 *
 *  @param[in]  index  语音提示索引。
 *  @note       定义由集成方提供（app/rtc/hw.c），转发到 axk_audio_set_sys_voic_index。
 */
void set_sys_voic_index(int index);

/** 系统语音提示条目：一段 Opus 帧数据及其字节长度。 */
typedef struct {
    const uint8_t *data;   /**< Opus 帧数据指针 */
    uint32_t      len;     /**< 数据字节长度 */
} axk_voic_entry_t;

/**
 * @brief 注入系统语音提示表（index 1..count）。
 *
 *  @param[in]  table  语音条目数组（index 1 对应 table[0]）。
 *  @param[in]  count  条目数量。
 *  @return     N/A
 *  @retval     N/A
 *  @note       由集成方在启动时注入产品语音资源；核心库按 index 查表播放。
 *  @see        axk_audio_play_sys_voic()
 */
void axk_audio_set_voic_table(const axk_voic_entry_t *table, int count);

/**
 * @brief 查询某个语音索引是否有可播放音频。
 *
 * @param[in]  index  语音提示索引（1 起）。
 * @return     1=可播放，0=越界或空槽。
 * @note       9~19 在百度产品线为空槽；play-tone 等调试命令应先查询。
 */
int axk_audio_is_voic_available(int index);

/** @brief 激活提示音触发事件（非阻塞，仅置状态）。 */
typedef enum {
    AXK_AUDIO_PROMPT_GOT_IP = 0,   /**< Wi-Fi 拿到 IP */
    AXK_AUDIO_PROMPT_CONNECTING,   /**< 开始连接云端（清缺参数计时） */
    AXK_AUDIO_PROMPT_READY,        /**< 云端 READY（真正可对话） */
    AXK_AUDIO_PROMPT_CONN_FAIL,    /**< 连接失败/媒体就绪超时 */
    AXK_AUDIO_PROMPT_LICENSE_FAIL, /**< License 拒绝/永久失败 */
    AXK_AUDIO_PROMPT_WAIT_PARAM,   /**< 等待四元组 */
    AXK_AUDIO_PROMPT_DISCONNECTED, /**< 云端连接断开 */
    AXK_AUDIO_PROMPT_DIALOG_START, /**< 用户开始对话（唤醒） */
    AXK_AUDIO_PROMPT_DIALOG_END,   /**< 对话结束 */
    AXK_AUDIO_PROMPT_PROV_ENTER,   /**< 进入配网：重置首次联网/断连提示状态 */
    AXK_AUDIO_PROMPT_CANCEL,       /**< 取消待播的激活提示（进入配网等） */
} axk_audio_prompt_event_t;

/**
 * @brief 通知激活提示状态机一个事件。
 *
 * @param[in]  event  事件类型。
 * @note        只置标志/时间戳，不阻塞调用方；由提示音播放任务统一决策。
 */
void axk_audio_prompt_notify(axk_audio_prompt_event_t event);

/** @brief 系统语音提示播放任务（FreeRTOS）。
 *
 *  @param[in]  param   任务参数（未使用，传 NULL）。
 *  @return     N/A
 *  @retval     N/A
 *  @note       作为独立的 FreeRTOS 任务运行；解码 Opus 音频并经语音器件播放。
 *  @see        axk_audio_set_sys_voic_index()
 */
void axk_audio_play_sys_task(void *param);

/** @brief 设置待播放的系统语音提示索引。
 *
 *  @param[in]  index   语音提示索引（1 起，与注入的语音表一一对应）。
 *  @return     N/A
 *  @retval     N/A
 *  @note       必须在 axk_audio_play_sys_voic() 或 axk_audio_play_sys_task() 之前调用。
 *  @see        axk_audio_play_sys_voic(), axk_audio_play_sys_task()
 */
void axk_audio_set_sys_voic_index(int index);

/** @brief 设置待播放的系统语音提示索引（可选跳过 ASR 控制）。
 *
 *  @param[in]  index            语音提示索引（1 起，与注入的语音表一一对应）。
 *  @param[in]  skip_asr_ctrl    非 0 表示本次播报不改变 ASR 使能状态（测试音播报用）。
 *  @return     N/A
 *  @retval     N/A
 *  @note       测试音播报（play-tone）应传入 1，使本次播报不改变 ASR 状态。
 *  @see        axk_audio_set_sys_voic_index, axk_audio_play_sys_voic
 */
void axk_audio_set_sys_voic_index_ex(int index, uint8_t skip_asr_ctrl);

/** @brief 尝试设置待播放的系统语音提示索引，并返回是否真正排入播放。
 *
 *  @param[in]  index  语音提示索引（1 起，与注入的语音表一一对应）。
 *  @return     1 表示已排入播放；0 表示被 OTA 独占门控丢弃。
 *  @note       启动流程播上电提示音时使用：被门控丢弃时调用方不应记为
 *              “已播”，待 OTA 判定结束（无需升级/升级失败）后由联网入口补播。
 *  @see        axk_audio_set_sys_voic_index, axk_audio_set_ota_suspend
 */
int axk_audio_try_set_sys_voic_index(int index);

/** @brief 停止当前系统语音提示（OTA 等独占场景）。
 *
 *  @note   打断正在播放的上电/连接提示音，并清掉待播索引；等待播放任务退出后返回。
 */
void axk_audio_stop_sys_voic(void);

/** @brief 系统提示音是否正在播放或已排队待播。
 *
 *  @return true 表示有提示音在播；配网扫描等占用主机的动作应让路。
 */
bool axk_audio_is_playing(void);

/** @brief 异步请求播放一条系统语音（不等待、不阻塞调用上下文）。
 *
 *  @param[in]  index  语音提示索引（1 起，与注入的语音表一一对应）。
 *  @note   供 ASR/UART 回调等禁止阻塞的上下文使用；由系统播放任务在空闲时播放。
 *          同一时刻只保留最后一条请求。
 */
void axk_audio_request_voic(uint8_t index);

/** @brief 请求应用语音器件音量（异步，在音频空闲时执行）。
 *
 *  @param[in]  level  语音器件音量等级（AXK_VB6824_VOL_MIN..MAX）。
 *  @note   音量命令先更新主音量；若当前有系统提示音或云端 TTS 在播，
 *          暂存本请求，等当前音频结束后、下一次回复开始前应用，避免
 *          切换 PA 造成播报卡顿。回复本身使用新音量。
 */
void axk_audio_request_volume(uint8_t level);

/** @brief 系统语音是否正在播放或存在待播请求。
 *
 *  @return true 表示音频忙；配网扫描等重射频动作应让位。
 */
bool axk_audio_is_busy(void);

/** @brief 激活提示（4 号“网络已连接”或 28 号“激活成功”）是否正在播放。
 *
 *  @return true 表示 4/28 正在播或已排队待播。
 *  @note   供配网收尾判断“语音是否已经响起”：先让用户听到结果，再关热点。
 */
bool axk_audio_activation_prompt_active(void);

/** @brief 设置 OTA 独占标志。
 *
 *  @param[in]  suspend  非 0 表示 OTA 独占：普通系统提示音不再排队，
 *                       OTA 提示音 22/23/24 仍允许。
 */
void axk_audio_set_ota_suspend(uint8_t suspend);

/** @brief 按索引播放系统语音提示，并带有 ASR 控制。
 *
 *  @param[in]  index   语音提示索引（1 起）。
 *  @return     N/A
 *  @retval     N/A
 *  @note       按索引控制 ASR 使能：index 8 播放前关闭 ASR，index 2/5 播放后开启；
 *              其余索引不改变 ASR 状态。
 *  @see        axk_audio_set_sys_voic_index(), axk_audio_play_sys_voic_with_pcm()
 */
void axk_audio_play_sys_voic(int index);

/** @brief 播放系统语音提示，并将 Opus 解码为 PCM。
 *
 *  @param[in]  index   语音提示索引（1 起）。
 *  @return     N/A
 *  @retval     N/A
 *  @note       播放前将 Opus 编码的语音提示解码为原始 PCM，再经语音器件播放。
 *  @see        axk_audio_play_sys_voic(), axk_audio_set_sys_voic_index()
 */
void axk_audio_play_sys_voic_with_pcm(int index);

#ifdef __cplusplus
}
#endif

#endif /* AXK_RTC_AUDIO_H */
