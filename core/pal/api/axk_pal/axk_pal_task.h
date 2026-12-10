/**
 * @file      axk_pal_task.h
 * @brief     RTOS 原语平台抽象层。
 * @author    Master-Yang
 * @date      2026-07-21
 * @version   1.0.0
 *
 * 任务、信号量、互斥锁、定时器与通知接口，
 * 须针对各目标平台实现。
 */

#ifndef AXK_PAL_TASK_H
#define AXK_PAL_TASK_H

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef void* axk_task_handle_t;
typedef void* axk_sem_handle_t;
typedef void* axk_mutex_handle_t;
typedef void* axk_timer_handle_t;

typedef void (*axk_task_fn)(void *arg);
typedef void (*axk_timer_cb)(axk_timer_handle_t timer);

/** @brief 创建新任务并将其加入就绪队列。
 *
 *  @param[out] handle      任务句柄输出。
 *  @param[in]  name        任务名称（用于调试）。
 *  @param[in]  stack_size  栈大小（字节）。
 *  @param[in]  priority    任务优先级（0 = 最低）。
 *  @param[in]  fn          任务入口函数。
 *  @param[in]  arg         传给任务的用户参数。
 *  @return     返回操作状态。
 *  @retval     0    成功。
 *  @retval     -1   失败（参数无效或内存不足）。
 *  @note       N/A。
 *  @see        axk_task_delete()
 */
int axk_task_create(axk_task_handle_t *handle, const char *name,
                     uint32_t stack_size, int priority,
                     axk_task_fn fn, void *arg);

/** @brief 删除任务并释放其资源。
 *
 *  @param[in] handle  任务句柄。传 NULL 表示删除当前调用任务。
 *  @return     N/A。
 *  @retval     N/A。
 *  @note       N/A。
 *  @see        axk_task_create()
 */
void axk_task_delete(axk_task_handle_t handle);

/** @brief 将调用任务延时指定毫秒数。
 *
 *  @param[in] ms  延时毫秒数。
 *  @return     N/A。
 *  @retval     N/A。
 *  @note       N/A。
 *  @see        N/A。
 */
void axk_task_delay_ms(uint32_t ms);

/** @brief 获取调度器启动以来的当前 tick 计数。
 *
 *  @return     当前 tick 计数（毫秒）。
 *  @retval     N/A。
 *  @note       N/A。
 *  @see        axk_task_delay_ms()
 */
uint32_t axk_task_get_tick_ms(void);

/** @brief 获取当前空闲堆内存大小（字节）。
 *
 *  @return     空闲堆大小（字节）。
 *  @retval     N/A。
 *  @note       N/A。
 *  @see        N/A。
 */
uint32_t axk_task_get_free_heap(void);

/** @brief 创建二进制信号量。
 *
 *  @param[out] handle  信号量句柄输出。
 *  @return     返回操作状态。
 *  @retval     0    成功。
 *  @retval     -1   失败（内存不足）。
 *  @note       N/A。
 *  @see        axk_sem_delete()
 */
int axk_sem_create(axk_sem_handle_t *handle);

/** @brief 删除二进制信号量并释放其资源。
 *
 *  @param[in] handle  信号量句柄。
 *  @return     N/A。
 *  @retval     N/A。
 *  @note       N/A。
 *  @see        axk_sem_create()
 */
void axk_sem_delete(axk_sem_handle_t handle);

/** @brief 以可选超时等待二进制信号量。
 *
 *  @param[in] handle      信号量句柄。
 *  @param[in] timeout_ms  超时毫秒数（0=非阻塞，0xFFFFFFFF=永久等待）。
 *  @return     返回操作状态。
 *  @retval     0    在超时内获取到信号量。
 *  @retval     -1   超时。
 *  @note       N/A。
 *  @see        axk_sem_give()
 */
int axk_sem_wait(axk_sem_handle_t handle, uint32_t timeout_ms);

/** @brief 在任务上下文中释放二进制信号量。
 *
 *  @param[in] handle  信号量句柄。
 *  @return     返回操作状态。
 *  @retval     0    成功。
 *  @retval     -1   失败。
 *  @note       N/A。
 *  @see        axk_sem_give_from_isr(), axk_sem_wait()
 */
int axk_sem_give(axk_sem_handle_t handle);

/** @brief 从中断服务例程中释放二进制信号量。
 *
 *  @param[in] handle  信号量句柄。
 *  @return     返回操作状态。
 *  @retval     0    成功。
 *  @retval     -1   失败。
 *  @note       只能在 ISR 上下文中调用。
 *  @see        axk_sem_give()
 */
int axk_sem_give_from_isr(axk_sem_handle_t handle);

/** @brief 创建互斥锁（非递归：同一任务不可重复加锁）。
 *
 *  @param[out] handle  互斥锁句柄输出。
 *  @return     返回操作状态。
 *  @retval     0    成功。
 *  @retval     -1   失败（内存不足）。
 *  @note       N/A。
 *  @see        axk_mutex_delete()
 */
int axk_mutex_create(axk_mutex_handle_t *handle);

/** @brief 删除互斥锁并释放其资源。
 *
 *  @param[in] handle  互斥锁句柄。
 *  @return     N/A。
 *  @retval     N/A。
 *  @note       N/A。
 *  @see        axk_mutex_create()
 */
void axk_mutex_delete(axk_mutex_handle_t handle);

/** @brief 以可选超时获取互斥锁。
 *
 *  @param[in] handle      互斥锁句柄。
 *  @param[in] timeout_ms  超时毫秒数（0=非阻塞，0xFFFFFFFF=永久等待）。
 *  @return     返回操作状态。
 *  @retval     0    在超时内获取到互斥锁。
 *  @retval     -1   超时。
 *  @note       N/A。
 *  @see        axk_mutex_unlock()
 */
int axk_mutex_lock(axk_mutex_handle_t handle, uint32_t timeout_ms);

/** @brief 释放互斥锁。
 *
 *  @param[in] handle  互斥锁句柄。
 *  @return     返回操作状态。
 *  @retval     0    成功。
 *  @retval     -1   失败（调用方不拥有该互斥锁）。
 *  @note       N/A。
 *  @see        axk_mutex_lock()
 */
int axk_mutex_unlock(axk_mutex_handle_t handle);

/** @brief 创建软件定时器。
 *
 *  @param[out] handle       定时器句柄输出。
 *  @param[in]  name         定时器名称（用于调试）。
 *  @param[in]  period_ms    定时器周期（毫秒）。
 *  @param[in]  auto_reload  1=自动重载，0=单次触发。
 *  @param[in]  callback     定时器回调函数。
 *  @return     返回操作状态。
 *  @retval     0    成功。
 *  @retval     -1   失败（内存不足）。
 *  @note       定时器不会自动启动；需调用 axk_timer_start()。
 *  @see        axk_timer_start(), axk_timer_delete()
 */
int axk_timer_create(axk_timer_handle_t *handle, const char *name,
                      uint32_t period_ms, int auto_reload,
                      axk_timer_cb callback);

/** @brief 启动软件定时器。
 *
 *  @param[in] handle  定时器句柄。
 *  @return     返回操作状态。
 *  @retval     0    成功。
 *  @retval     -1   失败。
 *  @note       N/A。
 *  @see        axk_timer_stop(), axk_timer_create()
 */
int axk_timer_start(axk_timer_handle_t handle);

/** @brief 停止软件定时器。
 *
 *  @param[in] handle  定时器句柄。
 *  @return     返回操作状态。
 *  @retval     0    成功。
 *  @retval     -1   失败。
 *  @note       N/A。
 *  @see        axk_timer_start()
 */
int axk_timer_stop(axk_timer_handle_t handle);

/** @brief 修改运行中定时器的周期。
 *
 *  @param[in] handle     定时器句柄。
 *  @param[in] period_ms  新周期（毫秒）。
 *  @return     返回操作状态。
 *  @retval     0    成功。
 *  @retval     -1   失败。
 *  @note       N/A。
 *  @see        axk_timer_create()
 */
int axk_timer_change_period(axk_timer_handle_t handle, uint32_t period_ms);

/** @brief 删除软件定时器并释放其资源。
 *
 *  @param[in] handle  定时器句柄。
 *  @return     N/A。
 *  @retval     N/A。
 *  @note       N/A。
 *  @see        axk_timer_create()
 */
void axk_timer_delete(axk_timer_handle_t handle);

/** @brief 向任务发送通知（通知值自增）。
 *
 *  @param[in] handle  目标任务句柄。
 *  @return     返回操作状态。
 *  @retval     0    成功。
 *  @retval     -1   失败（句柄无效）。
 *  @note       N/A。
 *  @see        axk_task_notify_take()
 */
int axk_task_notify_give(axk_task_handle_t handle);

/** @brief 接收任务通知（递减/清零并返回计数）。
 *
 *  @param[in] handle      目标任务句柄（NULL = 当前调用任务）。
 *  @param[in] timeout_ms  超时毫秒数（0=非阻塞，0xFFFFFFFF=永久等待）。
 *  @return     通知计数（>0），超时返回 -1。
 *  @retval     >0   成功（上一次的通知计数）。
 *  @retval     -1   超时。
 *  @note       阻塞调用任务，直到收到通知或超时。
 *  @see        axk_task_notify_give()
 */
int axk_task_notify_take(axk_task_handle_t handle, uint32_t timeout_ms);

#ifdef __cplusplus
}
#endif

#endif /* AXK_PAL_TASK_H */
