/**
 * @file      axk_pal_log.h
 * @brief     支持可配置级别的日志平台抽象层。
 * @author    Master-Yang
 * @date      2026-07-21
 * @version   1.0.0
 */

#ifndef AXK_PAL_LOG_H
#define AXK_PAL_LOG_H

#include <stdarg.h>

#include "axk_config.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief 按指定级别输出一条日志消息。
 *
 *  @param[in] level  日志级别（由 AXK_LOG_LEVEL 过滤）。
 *  @param[in] fmt    printf 风格的格式字符串。
 *  @param[in] ...    格式字符串对应的可变参数。
 *  @return     N/A。
 *  @retval     N/A。
 *  @note       用户代码中请使用 AXK_LOGE/AXK_LOGW/AXK_LOGI/AXK_LOGD 宏。
 *  @see        N/A。
 */
void axk_pal_log(int level, const char *fmt, ...);

#if AXK_LOG_LEVEL >= AXK_LOG_LEVEL_ERROR
#define AXK_LOGE(fmt, ...) axk_pal_log(AXK_LOG_LEVEL_ERROR, fmt, ##__VA_ARGS__)
#else
#define AXK_LOGE(fmt, ...) ((void)0)
#endif

#if AXK_LOG_LEVEL >= AXK_LOG_LEVEL_WARN
#define AXK_LOGW(fmt, ...) axk_pal_log(AXK_LOG_LEVEL_WARN, fmt, ##__VA_ARGS__)
#else
#define AXK_LOGW(fmt, ...) ((void)0)
#endif

#if AXK_LOG_LEVEL >= AXK_LOG_LEVEL_INFO
#define AXK_LOGI(fmt, ...) axk_pal_log(AXK_LOG_LEVEL_INFO, fmt, ##__VA_ARGS__)
#else
#define AXK_LOGI(fmt, ...) ((void)0)
#endif

#if AXK_LOG_LEVEL >= AXK_LOG_LEVEL_DEBUG
#define AXK_LOGD(fmt, ...) axk_pal_log(AXK_LOG_LEVEL_DEBUG, fmt, ##__VA_ARGS__)
#else
#define AXK_LOGD(fmt, ...) ((void)0)
#endif

#ifdef __cplusplus
}
#endif

#endif /* AXK_PAL_LOG_H */
