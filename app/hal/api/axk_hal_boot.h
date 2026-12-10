/**
 * @file      axk_hal_boot.h
 * @brief     应用层 HAL —— 系统生命周期接口契约
 * @author    Master-Yang
 * @date      2026-08-21
 * @version   1.0.0
 *
 * 设计原则：
 * - 只覆盖系统级能力：系统初始化 / 复位 / 复位原因 / SDK 版本。
 * - 模块初始化（存储/串口/命令注册）由各自模块负责，app_main 编排顺序。
 * - 复位原因基于平台可靠证据判定（部分平台的看门狗复位状态寄存器不可信，
 *   实现改用 RETRAM 标记），无法判定返回 UNKNOWN。
 * - 版本信息 version_info 为 ABI 符号，由 app 产品配置层提供，本接口不含。
 * - 返回值约定：0 = 成功，负值 = 错误码。
 */

#ifndef AXK_HAL_BOOT_H
#define AXK_HAL_BOOT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* 复位原因（平台无关） */
typedef enum {
    AXK_HAL_BOOT_REASON_UNKNOWN,    /* 无法判定 */
    AXK_HAL_BOOT_REASON_COLD,       /* 冷启动（上电/断电） */
    AXK_HAL_BOOT_REASON_WARM,       /* 热复位（软件复位） */
    AXK_HAL_BOOT_REASON_WDT,        /* 看门狗复位 */
    AXK_HAL_BOOT_REASON_EXCEPTION,  /* 异常/崩溃复位 */
} axk_hal_boot_reason_t;

/**
 * @brief  系统级初始化（时钟/内存/控制台/网络栈就绪）。
 * @return  0 成功；负值错误码
 */
int axk_hal_boot_init(void);

/**
 * @brief  软件复位（重启系统）。
 */
void axk_hal_boot_reset(void);

/**
 * @brief  获取本次启动的复位原因。
 * @return  复位原因枚举；无法判定返回 AXK_HAL_BOOT_REASON_UNKNOWN
 */
axk_hal_boot_reason_t axk_hal_boot_get_reset_reason(void);

/**
 * @brief  获取 SDK 版本字符串（平台事实，用于 boot banner 等）。
 * @param[out]  ver  版本字符串指针（不可为 NULL）
 * @return  0 成功；负值错误码
 */
int axk_hal_boot_get_sdk_version(const char **ver);

#endif /* AXK_HAL_BOOT_H */
