/**
 * @file      axk_pal_log.c
 * @brief     BL616CL 线程安全日志实现。
 * @author    Master-Yang
 * @date      2026-07-21
 * @version   1.1.0
 */

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>

#if AXK_LOG_MUTEX_ENABLE
#include "FreeRTOS.h"
#include "semphr.h"
#endif

#include "axk_pal/axk_pal_log.h"

#if AXK_LOG_MUTEX_ENABLE

static SemaphoreHandle_t s_log_mutex = NULL;

// 首次使用时惰性初始化日志互斥锁。
static void axk_log_mutex_init(void) {
    if (s_log_mutex == NULL) {
        s_log_mutex = xSemaphoreCreateMutex();
    }
}

// 获取日志互斥锁（阻塞直到可用）。
static void axk_log_mutex_lock(void) {
    axk_log_mutex_init();
    if (s_log_mutex) {
        xSemaphoreTake(s_log_mutex, portMAX_DELAY);
    }
}

// 释放日志互斥锁。
static void axk_log_mutex_unlock(void) {
    if (s_log_mutex) {
        xSemaphoreGive(s_log_mutex);
    }
}

#else
#define axk_log_mutex_lock()    ((void)0)
#define axk_log_mutex_unlock()  ((void)0)
#endif

// 当日志级别不超过编译期阈值时输出日志消息。
void axk_pal_log(int level, const char *fmt, ...) {
    /* 调试输出开关：出厂默认为关闭，由控制台 log-enable 命令切换 */
    extern uint8_t printf_enble;

    if (level > AXK_LOG_LEVEL) {
        return;
    }
    if (!printf_enble) {
        return;
    }

    va_list args;
    va_start(args, fmt);
    vprintf(fmt, args);
    va_end(args);
}
