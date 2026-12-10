/**
 * @file      axk_pal_audio.h
 * @brief     音频播放与录音的平台抽象层。
 * @author    Master-Yang
 * @date      2026-07-21
 * @version   1.0.0
 */

#ifndef AXK_PAL_AUDIO_H
#define AXK_PAL_AUDIO_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include "axk_pal/axk_pal_volume_type.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief 音频数据回调。
 *  @param[in] data  PCM 数据（16bit，16kHz，单声道）。
 *  @param[in] len   数据长度（字节）。
 */
typedef void (*axk_audio_data_cb)(const uint8_t *data, size_t len);

/** @brief 初始化音频硬件子系统。
 *
 *  @return     返回操作状态。
 *  @retval     0    成功。
 *  @retval     -1   失败。
 *  @note       必须在任何其他音频操作之前调用。
 *  @see        axk_pal_audio_deinit()
 */
int axk_pal_audio_init(void);

/** @brief 反初始化音频硬件子系统并释放资源。
 *
 *  @return     N/A。
 *  @retval     N/A。
 *  @note       N/A。
 *  @see        axk_pal_audio_init()
 */
void axk_pal_audio_deinit(void);

/** @brief 播放 Opus 编码的音频数据（阻塞）。
 *
 *  @param[in] data  Opus 编码的音频数据缓冲区。
 *  @param[in] len   音频数据长度（字节）。
 *  @return     返回操作状态。
 *  @retval     0    成功。
 *  @retval     -1   失败（data 为 NULL 或长度为 0）。
 *  @note       PAL 实现每次调用必须自增唯一的 audio_id。
 *              语音器件将 audio_id=0 视为无效/低优先级。
 *  @see        axk_pal_audio_stop()
 */
int axk_pal_audio_play(const uint8_t *data, size_t len);

/** @brief 停止当前音频播放。
 *
 *  @return     返回操作状态。
 *  @retval     0    成功。
 *  @retval     -1   失败。
 *  @note       N/A。
 *  @see        axk_pal_audio_play()
 */
int axk_pal_audio_stop(void);

/** @brief 使用回调函数开始音频录音，回调接收输入数据。
 *
 *  @param[in] callback  用于接收录音 PCM 数据的回调函数（16bit，16kHz，单声道）。
 *  @return     返回操作状态。
 *  @retval     0    成功。
 *  @retval     -1   失败。
 *  @note       N/A。
 *  @see        axk_pal_audio_record_stop()
 */
int axk_pal_audio_record_start(axk_audio_data_cb callback);

/** @brief 停止音频录音。
 *
 *  @return     返回操作状态。
 *  @retval     0    成功。
 *  @retval     -1   失败。
 *  @note       N/A。
 *  @see        axk_pal_audio_record_start()
 */
int axk_pal_audio_record_stop(void);

/** @brief 设置硬件音频音量等级。
 *
 *  @param[in] vol  语音器件硬件等级（范围 5-31），非百分比。
 *  @return     返回操作状态。
 *  @retval     0    成功。
 *  @retval     -1   失败。
 *  @note       使用 axk_volume_set() 将百分比转换为硬件等级。
 *  @see        axk_vb_volume_t
 */
int axk_pal_audio_set_volume(axk_vb_volume_t vol);

/** @brief 检查音频当前是否正在播放。
 *
 *  @return     正在播放返回 true，否则返回 false。
 *  @retval     true   音频正在播放。
 *  @retval     false  音频未在播放。
 *  @note       N/A。
 *  @see        axk_pal_audio_play()
 */
bool axk_pal_audio_is_playing(void);

#ifdef __cplusplus
}
#endif

#endif /* AXK_PAL_AUDIO_H */
