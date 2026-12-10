/**
 * @file      axk_rtc_asr.h
 * @brief     RTC 唤醒词/ASR 处理接口
 * @author    Master-Yang
 * @date      2026-08-28
 * @version   1.0.0
 *
 * 唤醒词回调与配网/连续对话标记。
 */

#ifndef AXK_RTC_ASR_H
#define AXK_RTC_ASR_H

#include <stdbool.h>
#include <stdint.h>

/* 配网模式标记（跨模块共享） */
extern bool enbleBlufi;

/* 连续对话模式开关 */
extern bool USE_VAD;

/* 最近一次用户语音交互的系统节拍（会话连接等待顺延用） */
extern volatile uint32_t g_axk_user_activity_tick;

/**
 * @brief  百度 RTC 唤醒词/ASR 数据回调。
 * @param[in]  data  ASR 数据指针
 * @param[in]  len   ASR 数据长度（字节）
 * @return  0 处理完成（含工厂能量包跳过路径）；负值错误码
 * @note   注册到 set_asr_callback()；唤醒词触发会话启动/打断。
 */
int axk_rtc_asr_callback(char *data, int len);

#endif /* AXK_RTC_ASR_H */
