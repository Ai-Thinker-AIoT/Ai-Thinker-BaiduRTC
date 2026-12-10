/**
 * @file      at.h
 * @brief     AT 命令集模块
 * @author    Master-Yang
 * @date      2026-08-28
 * @version   1.0.0
 *
 * 产品调试/产测 AT 命令集：命令表注册与串口唤醒回调挂载。
 * 输出经 printf_at（SDK console，ABI 符号）。
 */

#ifndef AXK_AT_MODULE_H
#define AXK_AT_MODULE_H

#include "axk_module.h"

/* AT 模块描述符（app_main 挂载） */
extern const axk_module_t g_axk_at_module;

#endif /* AXK_AT_MODULE_H */
