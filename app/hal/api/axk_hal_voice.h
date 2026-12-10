/**
 * @file      axk_hal_voice.h
 * @brief     语音模块 HAL 契约（板载语音器件）。
 * @author    Master-Yang
 * @date      2026-09-21
 * @version   1.0.0
 *
 * 定义 app 对板载语音器件的抽象：通信链路、器件控制与事件上报。业务代码只依赖
 * 本契约，器件实现由芯片层在 components/ 内提供，替换器件时不必改动业务。
 *
 * 与 PAL 音频契约的分工：播放、停播、录音开关与音量等级属音频通路，见
 * core/pal/api/axk_pal/axk_pal_audio.h；本契约承载通信链路与器件级控制、事件。
 *
 * 事件回调运行在串口接收上下文，禁止阻塞。
 */

#ifndef AXK_HAL_VOICE_H
#define AXK_HAL_VOICE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** 器件数据回调：data 为器件上报的原始负载，len 为长度；返回 0 表示已处理。 */
typedef int (*axk_hal_voice_data_cb_t)(char *data, int len);

/** 器件事件回调集合：注册时仅非 NULL 的字段生效，未给出的字段保持原有回调。 */
typedef struct {
    axk_hal_voice_data_cb_t on_mic_record;   /**< 上行音频帧 */
    axk_hal_voice_data_cb_t on_asr_result;   /**< 离线识别结果 */
    axk_hal_voice_data_cb_t on_uart_wakeup;  /**< 器件经串口上报的唤醒事件 */
} axk_hal_voice_cbs_t;

/** 器件固件升级检测回调：由器件侧在版本比对时调用。 */
typedef int (*axk_hal_voice_ota_cb_t)(const char *host_version, const char *device_version);

/* ======================== 通信链路 ======================== */

/**
 * @brief   初始化与器件的通信链路（引脚与波特率取自板配置）。
 * @return  0 成功，负值失败
 */
int axk_hal_voice_init(void);

/**
 * @brief   使能器件通道接收，在消费端（读取任务）就绪后调用。
 * @return  0 成功，负值失败
 */
int axk_hal_voice_rx_enable(void);

/* ======================== 器件控制 ======================== */

/**
 * @brief   等待器件就绪（以版本应答为判据，不复位器件）。
 * @param   probe_ms   单轮等待毫秒数
 * @param   probe_max  探测轮数上限
 * @return  1 已就绪；0 未探测到应答
 */
int axk_hal_voice_wait_ready(uint32_t probe_ms, int probe_max);

/**
 * @brief   读取本地语音模块升级包的版本字符串（media 分区包头）。
 * @param   out      输出缓冲区
 * @param   out_len  缓冲区长度
 * @return  0 成功；负值无有效包或分区不可用
 * @note    仅反映 616CL 本地存放的升级包；读取过程可能触发底层分区日志，
 *          调用方可临时关闭 printf 门控以获得干净输出。
 */
int axk_hal_voice_get_package_version(char *out, size_t out_len);

/**
 * @brief   控制器件麦克风上报开关。
 * @param   enable  true 开始上报；false 停止上报
 * @return  0 成功，负值失败
 */
int axk_hal_voice_record_ctrl(bool enable);

/**
 * @brief   查询器件是否支持带开关字节的麦克风上报控制。
 *
 * 仅当器件固件按 enable 字节启停上报时返回 true。返回 false 时调用方
 * 不得下发该命令，按器件默认连续上报处理，由回调侧按会话状态过滤。
 * @return  true 支持；false 不支持
 */
bool axk_hal_voice_record_ctrl_supported(void);

/**
 * @brief   触发器件唤醒（唤醒应答与识别启动由器件完成）。
 * @param   wakeup_time  器件约定的唤醒时长参数
 * @return  0 成功，负值失败
 */
int axk_hal_voice_wake(uint8_t wakeup_time);

/**
 * @brief   续期器件的本地命令窗口。
 * @return  0 成功，负值当前器件不支持或发送失败
 * @note    主机在云端 TTS 自然播完后调用。器件窗口仍在时只重置计时；窗口已过期
 *          时静默恢复到命令识别状态，不播提示音、不重复上报唤醒。VB6824 无等价命令。
 */
int axk_hal_voice_wake_renew(void);

/** 离线本地音乐控制动作：由器件执行播放/暂停/切歌并给本地提示。 */
typedef enum {
    AXK_HAL_VOICE_MUSIC_PLAY = 0,
    AXK_HAL_VOICE_MUSIC_PAUSE,
    AXK_HAL_VOICE_MUSIC_NEXT,
    AXK_HAL_VOICE_MUSIC_PREV,
} axk_hal_voice_music_action_t;

/**
 * @brief   控制器件本地音乐（播放/暂停/切歌）。
 * @param   action  音乐动作
 * @return  0 成功；负值当前器件不支持或发送失败
 * @note    云端在听时由业务层让位，不调用；离线时由器件本地执行并播提示。
 */
int axk_hal_voice_music_ctrl(axk_hal_voice_music_action_t action);

/**
 * @brief   进入或退出工厂模式。
 * @param   enter  true 进入，false 退出
 * @return  0 成功，负值失败
 */
int axk_hal_voice_factory_mode(bool enter);

/**
 * @brief   清空上一次的工厂模式自检结果。
 * @return  0 成功，负值失败
 * @note    在发送进入命令前调用，避免上一次结果被本次等待误认为有效。
 */
int axk_hal_voice_factory_reset_result(void);

/**
 * @brief   取消正在进行的工厂模式结果等待。
 * @return  0 成功，负值失败
 * @note    退出工厂模式时调用；等待中的 wait_result 立即返回 -2。
 */
int axk_hal_voice_factory_cancel_wait(void);

/**
 * @brief   等待工厂模式自检结果。
 * @param   status      输出 1 字节状态；可为 NULL
 * @param   timeout_ms  等待超时
 * @return  1 收到结果；0 超时；-1 当前器件不支持该结果；-2 已取消
 * @note    部分语音模组提供 01/88 自检结果；仅以 energy 事件上报的器件不支持本接口。
 */
int axk_hal_voice_factory_wait_result(uint8_t *status, uint32_t timeout_ms);

/**
 * @brief   发送一帧工厂测试音（500 Hz 正弦 PCM，320 字节/10 ms）。
 * @return  0 成功；负值当前器件不支持或发送失败
 * @note    经 0x20/0x81 发送；仅以 energy 流上报产测数据的语音模组不支持本接口。
 */
int axk_hal_voice_factory_tone_frame(void);

/**
 * @brief   清空器件接收残留并重新开始接收（会话重开前清理）。
 * @return  0 成功，负值失败
 */
int axk_hal_voice_reset_stream(void);

/* ======================== 事件与任务 ======================== */

/**
 * @brief   注册器件事件回调。
 * @param   cbs  回调集合，仅非 NULL 字段生效
 * @return  0 成功，负值失败
 */
int axk_hal_voice_set_cbs(const axk_hal_voice_cbs_t *cbs);

/**
 * @brief   注册器件固件升级检测回调。
 * @param   cb  回调函数，NULL 表示注销
 * @return  0 成功，负值失败
 */
int axk_hal_voice_set_ota_cb(axk_hal_voice_ota_cb_t cb);

/**
 * @brief   查询本地语音模组升级包是否待执行。
 *
 * 上电后尽早调用，用于在播上电提示音前判定 OTA，压制普通提示。只读包头/
 * 版本 KV，不启动升级。不具备本地 OTA 的器件返回 false。
 * @return  true 有有效且版本/构建标识不同的本地包；false 无包/已应用/不支持
 */
bool axk_hal_voice_ota_pending(void);

/**
 * @brief   器件读取任务入口，供业务创建常驻任务时使用。
 * @param   param  未使用
 */
void axk_hal_voice_read_task(void *param);

#endif /* AXK_HAL_VOICE_H */
