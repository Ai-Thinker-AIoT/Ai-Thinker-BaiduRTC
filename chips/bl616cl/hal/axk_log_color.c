/**
 * @file      axk_log_color.c
 * @brief     BL616CL 控制台调试日志着色。
 * @author    Master-Yang
 * @date      2026-11-13
 * @version   1.0.0
 *
 * 轻量着色方案：不迁移现有打印调用，在 SDK 的 printf/vprintf 输出点按格式串
 * 关键字选择颜色。普通日志蓝色、错误红色、警告黄色、成功绿色；协议通道
 * printf_at 不经过本函数，JSON 保持纯文本。颜色只在日志开关 1 下出现。
 *
 * 着色是启发式的：格式串里出现 ERROR/FAILED/fail/timeout 等判为错误，
 * WARNING/warn/retry/busy/skip 等判为警告，PASS/READY/success/Connected
 * 等判为成功，其余为普通。多任务并发时颜色码可能与正文交错，不影响日志内容。
 */

#include <stdarg.h>
#include <stddef.h>
#include <string.h>

#include "axk_config.h"
#include "console_output.h"

/* SDK 控制台格式化输出：与协议通道共用，不经过颜色包装。 */
extern int console_vsnprintf(const char *fmt, va_list args);

#define AXK_LOG_COLOR_RED     "\033[0;31m"
#define AXK_LOG_COLOR_YELLOW  "\033[0;33m"
#define AXK_LOG_COLOR_GREEN   "\033[0;32m"
#define AXK_LOG_COLOR_BLUE    "\033[0;34m"
#define AXK_LOG_COLOR_RESET   "\033[0m"

/**
 * @brief 按格式串关键字选择日志颜色。
 * @param  fmt  printf 风格格式串，不包含已展开的参数。
 * @return 颜色转义串。
 */
static const char *axk_log_pick_color(const char *fmt)
{
    if (strstr(fmt, "ERROR") != NULL || strstr(fmt, "FAILED") != NULL ||
        strstr(fmt, "Failed") != NULL || strstr(fmt, "fail") != NULL ||
        strstr(fmt, "Error") != NULL || strstr(fmt, "error") != NULL ||
        strstr(fmt, "connect timeout") != NULL ||
        strstr(fmt, "timed out") != NULL ||
        strstr(fmt, "abnormal") != NULL || strstr(fmt, "assert") != NULL ||
        strstr(fmt, "not implemented") != NULL || strstr(fmt, "not ready") != NULL ||
        strstr(fmt, "invalid") != NULL || strstr(fmt, "Invalid") != NULL) {
        return AXK_LOG_COLOR_RED;
    }

    if (strstr(fmt, "WARNING") != NULL || strstr(fmt, "Warning") != NULL ||
        strstr(fmt, "warn") != NULL || strstr(fmt, "Retry ") != NULL ||
        strstr(fmt, "retry ") != NULL || strstr(fmt, "retrying") != NULL ||
        strstr(fmt, "busy") != NULL ||
        strstr(fmt, "skip") != NULL || strstr(fmt, "Skipped") != NULL ||
        strstr(fmt, "defer") != NULL || strstr(fmt, "lost") != NULL ||
        strstr(fmt, "Lost") != NULL || strstr(fmt, "disconnect") != NULL ||
        strstr(fmt, "Disconnected") != NULL || strstr(fmt, "DISCONNECT") != NULL ||
        strstr(fmt, "reconnect") != NULL || strstr(fmt, "Reconnect") != NULL) {
        return AXK_LOG_COLOR_YELLOW;
    }

    if (strstr(fmt, "PASS") != NULL || strstr(fmt, "SUCCESS") != NULL ||
        strstr(fmt, "success") != NULL || strstr(fmt, "ready") != NULL ||
        strstr(fmt, "READY") != NULL || strstr(fmt, "Connected") != NULL ||
        strstr(fmt, " OK") != NULL) {
        return AXK_LOG_COLOR_GREEN;
    }

    return AXK_LOG_COLOR_BLUE;
}

/**
 * @brief 带颜色的控制台格式化输出。
 * @param  fmt  printf 风格格式串。
 * @param  ap   已展开的可变参数。
 * @return 实际写入的字符数。
 * @note   格式串本身已带颜色转义时（如 lwIP 的 DHCP 行）不再重复包裹。
 */
int axk_log_vprintf_colored(const char *fmt, va_list ap)
{
    if (fmt == NULL) {
        return 0;
    }

#if AXK_LOG_COLOR
    if (fmt[0] == '\033') {
        return console_vsnprintf(fmt, ap);
    }

    const char *color = axk_log_pick_color(fmt);
    (void)bflb_console_write(color, strlen(color));
    int len = console_vsnprintf(fmt, ap);
    (void)bflb_console_write(AXK_LOG_COLOR_RESET, sizeof(AXK_LOG_COLOR_RESET) - 1);
    return len;
#else
    return console_vsnprintf(fmt, ap);
#endif
}
