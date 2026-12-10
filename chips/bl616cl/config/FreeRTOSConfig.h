/**
 * @file      FreeRTOSConfig.h
 * @brief     BL616CL 平台的 FreeRTOS 内核配置。
 * @author    Master-Yang
 * @date      2026-09-11
 * @version   1.0.0
 *
 * 取值保证业务代码的调度语义：时基 1000Hz、任务优先级上限 32、静态分配与
 * 软件定时器/互斥量开启、低功耗空闲（tickless idle）关闭。
 *
 * 堆由本平台 FreeRTOS 端口的 heap_3 提供（对标准 malloc/free 的封装），
 * 因此不定义 configTOTAL_HEAP_SIZE，运行时堆大小由链接脚本的堆区决定。
 */

#ifndef FREERTOS_CONFIG_H
#define FREERTOS_CONFIG_H

#include <stdio.h>

#define configUSE_PREEMPTION                    1
#define configUSE_IDLE_HOOK                     0
#define configUSE_TICK_HOOK                     0
#define configUSE_TICKLESS_IDLE                 0
#define configCPU_CLOCK_HZ                      ((uint32_t)(1 * 1000 * 1000))
#define configTICK_RATE_HZ                      ((TickType_t)1000)
#define configMAX_PRIORITIES                    (32)
#define configMINIMAL_STACK_SIZE                ((unsigned short)128)
#define configMAX_TASK_NAME_LEN                 (16)

#define configSUPPORT_STATIC_ALLOCATION         1
#define configSUPPORT_DYNAMIC_ALLOCATION        1
#define configUSE_16_BIT_TICKS                  0
#define configIDLE_SHOULD_YIELD                 1
#define configUSE_MUTEXES                       1
#define configUSE_RECURSIVE_MUTEXES             1
#define configUSE_COUNTING_SEMAPHORES           1
#define configQUEUE_REGISTRY_SIZE               8
#define configUSE_APPLICATION_TASK_TAG          0

#define configCHECK_FOR_STACK_OVERFLOW          2
#define configUSE_MALLOC_FAILED_HOOK            1
#define configUSE_TRACE_FACILITY                1
#define configUSE_STATS_FORMATTING_FUNCTIONS    1
#define configGENERATE_RUN_TIME_STATS           0
#define configUSE_PORT_OPTIMISED_TASK_SELECTION 1
#define configUSE_POSIX_ERRNO                   1

/* 软件定时器：回调运行在定时器服务任务中 */
#define configUSE_TIMERS                        1
#define configTIMER_TASK_PRIORITY               (configMAX_PRIORITIES - 1)
#define configTIMER_QUEUE_LENGTH                4
#define configTIMER_TASK_STACK_DEPTH            (1024)

/* 协程（co-routine）不使用 */
#define configUSE_CO_ROUTINES                   0
#define configMAX_CO_ROUTINE_PRIORITIES         (2)

/* 按需裁剪 API，保留业务层使用到的接口 */
#define INCLUDE_vTaskPrioritySet                1
#define INCLUDE_uxTaskPriorityGet               1
#define INCLUDE_vTaskDelete                     1
#define INCLUDE_vTaskCleanUpResources           1
#define INCLUDE_vTaskSuspend                    1
#define INCLUDE_vTaskDelayUntil                 1
#define INCLUDE_vTaskDelay                      1
#define INCLUDE_eTaskGetState                   1
#define INCLUDE_xTimerPendFunctionCall          1
#define INCLUDE_xTaskAbortDelay                 1
#define INCLUDE_xTaskGetHandle                  1
#define INCLUDE_xSemaphoreGetMutexHolder        1
#define INCLUDE_uxTaskGetStackHighWaterMark     1
#define INCLUDE_pcTaskGetTaskName               1

/* 断言输出文件名、函数名与断言行号，便于定位故障 */
#define configASSERT(x)                                 \
    if ((x) == 0) {                                     \
        printf("file [%s]\r\n", __FILE__);              \
        printf("func [%s]\r\n", __FUNCTION__);          \
        printf("line [%d]\r\n", __LINE__);              \
        printf("%s\r\n", (const char *)(#x));           \
        vAssertCalled();                                \
    }

void vAssertCalled(void);

#endif /* FREERTOS_CONFIG_H */
