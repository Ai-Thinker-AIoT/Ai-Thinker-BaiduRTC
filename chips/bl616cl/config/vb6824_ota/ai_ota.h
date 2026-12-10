/**
 * @file      ai_ota.h
 * @brief     语音协议层联网 OTA 接口声明头（仅用于协议层重建）
 * @author    Master-Yang
 * @date      2026-09-16
 * @version   1.1.0
 *
 * 本芯片的联网 OTA 由芯片层 axk_http_ota.c 实现；本文件仅供厂商 uart_ota.c
 * 的 #include 通过，不声明平台客户端接口。
 */

#ifndef AXK_AI_OTA_SHIM_H
#define AXK_AI_OTA_SHIM_H

#include <stdbool.h>

/* 语音模块升级进行中标志：由芯片参考配置定义，升级状态灯与状态上报引用。 */
extern bool ota_running;

#endif /* AXK_AI_OTA_SHIM_H */
