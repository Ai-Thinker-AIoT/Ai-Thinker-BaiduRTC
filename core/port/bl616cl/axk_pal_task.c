/**
 * @file      axk_pal_task.c
 * @brief     BL616CL 平台基于 FreeRTOS 实现的任务/信号量/互斥锁/定时器 PAL。
 * @author    Master-Yang
 * @date      2026-07-21
 * @version   1.0.0
 *
 * 将 axk_pal_task.h 定义的原语接口映射到 FreeRTOS API。
 */

#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"
#include "timers.h"

#include "axk_pal/axk_pal_task.h"

/* ======================== 任务 ======================== */

// 创建新的 FreeRTOS 任务并将其加入调度器。
int axk_task_create(axk_task_handle_t *handle, const char *name,
                     uint32_t stack_size, int priority,
                     axk_task_fn fn, void *arg)
{
    BaseType_t ret;
    TaskHandle_t task_handle = NULL;

    ret = xTaskCreate((TaskFunction_t)fn, name,
                      (uint16_t)(stack_size / sizeof(StackType_t)),
                      arg, (UBaseType_t)priority, &task_handle);

    if (ret != pdPASS || task_handle == NULL) {
        return -1;
    }

    *handle = (axk_task_handle_t)task_handle;
    return 0;
}

// 删除 FreeRTOS 任务并释放其资源。
void axk_task_delete(axk_task_handle_t handle)
{
    vTaskDelete((TaskHandle_t)handle);
}

// 延时当前任务指定的毫秒数。
void axk_task_delay_ms(uint32_t ms)
{
    vTaskDelay(pdMS_TO_TICKS(ms));
}

// 获取当前 FreeRTOS 心跳计数值并转换为毫秒。
uint32_t axk_task_get_tick_ms(void)
{
    TickType_t ticks = xTaskGetTickCount();
    return (uint32_t)((uint64_t)ticks * 1000 / configTICK_RATE_HZ);
}

// 获取空闲堆内存大小（单位：字节）。
uint32_t axk_task_get_free_heap(void)
{
    return (uint32_t)xPortGetFreeHeapSize();
}

/* ======================== 信号量 ======================== */

// 创建基于 FreeRTOS 实现的二值信号量。
int axk_sem_create(axk_sem_handle_t *handle)
{
    SemaphoreHandle_t sem = xSemaphoreCreateBinary();
    if (sem == NULL) {
        return -1;
    }
    *handle = (axk_sem_handle_t)sem;
    return 0;
}

// 删除二值信号量并释放其资源。
void axk_sem_delete(axk_sem_handle_t handle)
{
    vSemaphoreDelete((SemaphoreHandle_t)handle);
}

// 以可配置的超时时间等待二值信号量。
int axk_sem_wait(axk_sem_handle_t handle, uint32_t timeout_ms)
{
    // 空句柄防护：避免 xSemaphoreTake(NULL) 触发 configASSERT
    if (handle == NULL) return -1;

    TickType_t timeout;
    if (timeout_ms == 0) {
        timeout = 0;
    } else if (timeout_ms == 0xFFFFFFFF) {
        timeout = portMAX_DELAY;
    } else {
        timeout = pdMS_TO_TICKS(timeout_ms);
    }

    if (xSemaphoreTake((SemaphoreHandle_t)handle, timeout) == pdTRUE) {
        return 0;
    }
    return -1;
}

// 在任务上下文中释放二值信号量。
int axk_sem_give(axk_sem_handle_t handle)
{
    // 空句柄防护：避免 xSemaphoreGive(NULL) 触发 configASSERT
    if (handle == NULL) return -1;

    if (xSemaphoreGive((SemaphoreHandle_t)handle) == pdTRUE) {
        return 0;
    }
    return -1;
}

// 在中断服务函数中释放二值信号量。
int axk_sem_give_from_isr(axk_sem_handle_t handle)
{
    BaseType_t xHigherPriorityTaskWoken = pdFALSE;
    if (xSemaphoreGiveFromISR((SemaphoreHandle_t)handle,
                              &xHigherPriorityTaskWoken) == pdTRUE) {
        portYIELD_FROM_ISR(xHigherPriorityTaskWoken);
        return 0;
    }
    return -1;
}

/* ======================== 互斥锁 ======================== */

// 创建基于 FreeRTOS 实现的互斥锁（非递归：同一任务不可重复加锁）。
int axk_mutex_create(axk_mutex_handle_t *handle)
{
    SemaphoreHandle_t mtx = xSemaphoreCreateMutex();
    if (mtx == NULL) {
        return -1;
    }
    *handle = (axk_mutex_handle_t)mtx;
    return 0;
}

// 删除互斥锁并释放其资源。
void axk_mutex_delete(axk_mutex_handle_t handle)
{
    vSemaphoreDelete((SemaphoreHandle_t)handle);
}

// 以可配置的超时时间获取互斥锁。
int axk_mutex_lock(axk_mutex_handle_t handle, uint32_t timeout_ms)
{
    // 空句柄防护：避免 xSemaphoreTake(NULL) 触发 configASSERT
    if (handle == NULL) return -1;

    TickType_t timeout;
    if (timeout_ms == 0) {
        timeout = 0;
    } else if (timeout_ms == 0xFFFFFFFF) {
        timeout = portMAX_DELAY;
    } else {
        timeout = pdMS_TO_TICKS(timeout_ms);
    }

    if (xSemaphoreTake((SemaphoreHandle_t)handle, timeout) == pdTRUE) {
        return 0;
    }
    return -1;
}

// 释放互斥锁并交还给 FreeRTOS 调度器。
int axk_mutex_unlock(axk_mutex_handle_t handle)
{
    // 空句柄防护：避免 xSemaphoreGive(NULL) 触发 configASSERT
    if (handle == NULL) return -1;

    if (xSemaphoreGive((SemaphoreHandle_t)handle) == pdTRUE) {
        return 0;
    }
    return -1;
}

/* ======================== 定时器 ======================== */

/* 包装回调：FreeRTOS 定时器回调仅传递 TimerHandle_t，不传递用户上下文。 */
static void axk_timer_wrapper(TimerHandle_t xTimer)
{
    axk_timer_cb user_cb = (axk_timer_cb)pvTimerGetTimerID(xTimer);
    if (user_cb != NULL) {
        user_cb((axk_timer_handle_t)xTimer);
    }
}

// 创建基于 FreeRTOS 实现的软件定时器。
int axk_timer_create(axk_timer_handle_t *handle, const char *name,
                      uint32_t period_ms, int auto_reload,
                      axk_timer_cb callback)
{
    TimerHandle_t timer = xTimerCreate(
        name,
        pdMS_TO_TICKS(period_ms),
        auto_reload ? pdTRUE : pdFALSE,
        (void *)callback,
        axk_timer_wrapper);

    if (timer == NULL) {
        return -1;
    }
    *handle = (axk_timer_handle_t)timer;
    return 0;
}

// 启动 FreeRTOS 软件定时器。
int axk_timer_start(axk_timer_handle_t handle)
{
    if (xTimerStart((TimerHandle_t)handle, 0) == pdPASS) {
        return 0;
    }
    return -1;
}

// 停止 FreeRTOS 软件定时器。
int axk_timer_stop(axk_timer_handle_t handle)
{
    if (xTimerStop((TimerHandle_t)handle, 0) == pdPASS) {
        return 0;
    }
    return -1;
}

// 修改运行中的 FreeRTOS 软件定时器的周期。
int axk_timer_change_period(axk_timer_handle_t handle, uint32_t period_ms)
{
    if (xTimerChangePeriod((TimerHandle_t)handle, pdMS_TO_TICKS(period_ms), 0) == pdPASS) {
        return 0;
    }
    return -1;
}

// 删除 FreeRTOS 软件定时器并释放其资源。
void axk_timer_delete(axk_timer_handle_t handle)
{
    xTimerDelete((TimerHandle_t)handle, 0);
}

/* ======================== 任务通知 ======================== */

// 发送任务通知（递增目标任务的通知值）。
int axk_task_notify_give(axk_task_handle_t handle)
{
    if (xTaskNotifyGive((TaskHandle_t)handle) == pdPASS) {
        return 0;
    }
    return -1;
}

// 以可配置的超时时间接收任务通知（递减通知值并返回计数值）。
int axk_task_notify_take(axk_task_handle_t handle, uint32_t timeout_ms)
{
    TickType_t timeout;
    if (timeout_ms == 0) {
        timeout = 0;
    } else if (timeout_ms == 0xFFFFFFFF) {
        timeout = portMAX_DELAY;
    } else {
        timeout = pdMS_TO_TICKS(timeout_ms);
    }

    uint32_t val = ulTaskNotifyTake(pdTRUE, timeout);
    if (val > 0) {
        return (int)val;
    }
    return -1;
}
