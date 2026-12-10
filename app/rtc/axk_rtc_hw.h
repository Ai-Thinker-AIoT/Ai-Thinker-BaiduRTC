/**
 * @file      axk_rtc_hw.h
 * @brief     RTC 硬件初始化接口与共享全局
 * @author    Master-Yang
 * @date      2026-08-27
 * @version   1.0.0
 *
 * RTC 会话共享的硬件句柄、音频宏与初始化 API。
 * 部分全局被核心库 extern 引用（解码器/互斥锁/ASR 开关），勿改名。
 */

#ifndef AXK_RTC_HW_H
#define AXK_RTC_HW_H

#include <stdbool.h>
#include <stdint.h>

#include <FreeRTOS.h>
#include <task.h>
#include <timers.h>
#include <semphr.h>

#include <opus/opus.h>

#define BUFFER_SAMPLES (320 * 3)

extern OpusDecoder *g_axk_opus_decoder;
extern opus_int16 *g_axk_output_buffer;

/* 音频/Opus 宏 */
#define SAMPLE_RATE          (16000)
#define SAMPLE_COUNT         (SAMPLE_RATE / 1000 * 10)
#define OPUS_ONE_FRAME_SIZE  (320)

#define VB6824_MAX_VOLUME    (31)
#define VB6824_MIN_VOLUME    (5)

/* 共享全局 */
extern TimerHandle_t exitTimer;
extern uint8_t g_axk_exit_main_task_flag;
extern uint8_t g_axk_enable_asr;
extern uint16_t g_axk_audio_id;
extern SemaphoreHandle_t g_axk_decoder_mutex;
extern volatile bool g_axk_debug_enabled;
extern bool g_axk_boot_voice_done;

/**
 * @brief  初始化 RTC 硬件资源。
 * @return  0 成功；负值错误码（任务/定时器/互斥锁创建失败）
 */
int axk_rtc_hw_init(void);

/**
 * @brief  播放上电提示音 8（OTA 判定之后调用）。
 */
void axk_rtc_boot_prompt(void);

/**
 * @brief  请求退出 RTC 主任务（兼容预编译库 delete_xiaozhi_task 符号）。
 */
void axk_rtc_delete_task(void);

/**
 * @brief  启动全局看门狗（含 1s 喂狗定时器）。
 * @param[in]  timeout_ms 看门狗超时（毫秒），需大于喂狗周期
 */
void axk_rtc_start_global_wdt(int timeout_ms);

#endif /* AXK_RTC_HW_H */
