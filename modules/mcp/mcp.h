/**
 * @file      mcp.h
 * @brief     UART-MCP 协议输出模块
 * @author    Master-Yang
 * @date      2026-08-28
 * @version   1.0.0
 *
 * 订阅事件总线，将语义事件渲染为 MCP JSON 经 printf_at 输出。
 */

#ifndef AXK_MCP_MODULE_H
#define AXK_MCP_MODULE_H

#include "axk_module.h"

/* MCP 模块描述符（app_main 挂载） */
extern const axk_module_t g_axk_mcp_module;

#endif /* AXK_MCP_MODULE_H */
