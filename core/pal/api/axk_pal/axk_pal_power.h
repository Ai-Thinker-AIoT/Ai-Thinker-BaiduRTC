/**
 * @file      axk_pal_power.h
 * @brief     低功耗能力的 PAL 契约（预留）。
 * @author    Master-Yang
 * @date      2026-09-21
 * @version   1.0.0
 *
 * 定义芯片层应向业务提供的低功耗能力，以及业务表达"当前不可睡眠"的方式。
 *
 * 分工：
 * - 机制（睡眠档位、时钟与射频处理、唤醒判定）由芯片层实现；
 * - 唤醒源与档位取值属模组差异，取值来自模组档案（chips/<chip>/config）；
 * - 业务侧只声明约束：需要保持唤醒时注册否决回调，回调返回非 0 表示当前不可
 *   睡眠；业务不感知睡眠档位与唤醒源，也不直接调用进入/退出睡眠。
 *
 * 实现前提：需先确定省电指标（目标电流、续航、唤醒延迟），否则无法判定实现
 * 是否正确；此外部分平台需要额外的低功耗固件随镜像一同烧录。
 */

#ifndef AXK_PAL_POWER_H
#define AXK_PAL_POWER_H

#include <stdint.h>

/** 低功耗配置：取值来自模组档案，不由业务构造。 */
typedef struct {
    uint32_t wakeup_pin_mask;   /**< 可唤醒设备的引脚集合 */
    uint32_t idle_timeout_ms;   /**< 空闲达到该时长后才允许进入低功耗 */
    uint8_t  sleep_level;       /**< 睡眠档位 */
} axk_pal_power_cfg_t;

/** 睡眠否决回调：返回非 0 表示当前不可睡眠（例如正在放音、配网或升级）。 */
typedef int (*axk_pal_power_veto_cb_t)(void *arg);

/**
 * @brief   初始化低功耗能力。
 * @param   cfg  配置（来自模组档案）
 * @return  0 成功，负值失败
 */
int axk_pal_power_init(const axk_pal_power_cfg_t *cfg);

/**
 * @brief   进入低功耗。由策略模块在确认无否决后调用。
 * @return  0 成功，负值失败
 */
int axk_pal_power_enter(void);

/**
 * @brief   退出低功耗并恢复外设。外设的恢复由各外设驱动自行完成。
 * @return  0 成功，负值失败
 */
int axk_pal_power_exit(void);

/**
 * @brief   注册睡眠否决回调，供各模块声明"当前不可睡眠"。
 * @param   cb   回调函数，NULL 表示注销
 * @param   arg  回调透传参数
 * @return  0 成功，负值失败
 */
int axk_pal_power_register_veto(axk_pal_power_veto_cb_t cb, void *arg);

#endif /* AXK_PAL_POWER_H */
