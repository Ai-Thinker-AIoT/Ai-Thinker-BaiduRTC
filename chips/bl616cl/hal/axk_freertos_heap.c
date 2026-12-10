/**
 * @file      axk_freertos_heap.c
 * @brief     BL616CL 的 FreeRTOS 堆统计接口适配实现。
 * @author    Master-Yang
 * @date      2026-09-11
 * @version   1.0.0
 *
 * Bouffalo SDK 的 FreeRTOS 组件编译 heap_3（`pvPortMalloc`/`vPortFree` 直接
 * 转调 `malloc`/`free`），该实现不提供 `xPortGetFreeHeapSize()` 与
 * `xPortGetMinimumEverFreeHeapSize()`。业务层依赖这两个接口观测内存水位，
 * 因此在本文件内补齐端口符号，而不改动 SDK 源码。
 *
 * SDK 的 newlib 移植层把 `malloc`/`free` 重定向到 mm 组件的
 * `kmalloc`/`kfree`（`components/libc/newlib/port_memory.c`），故堆统计的
 * 权威来源是 mm 组件：
 *  - `kfree_size(0)`：返回全部活动堆空闲字节的总和，即当前空闲堆；
 *  - `kmin_free_size()`：返回运行期最低空闲字节数（仅在分配路径更新）。
 *
 * `kmin_free_size()` 依赖构建期打开的 `CONFIG_MM_ENABLE_MIN_FREE_TRACKING`，
 * 该宏由 `chips/bl616cl/build/CMakeLists.txt` 注入并同时作用于 mm 组件，
 * 使本文件与 libmm 的编译条件保持一致。
 */

#include "FreeRTOS.h"

#include "mm.h"

#if !IS_ENABLED(CONFIG_MM_ENABLE_MIN_FREE_TRACKING)
#error "BL616CL heap watermark requires CONFIG_MM_ENABLE_MIN_FREE_TRACKING=1"
#endif

size_t xPortGetFreeHeapSize(void)
{
    return kfree_size(0);
}

size_t xPortGetMinimumEverFreeHeapSize(void)
{
    return kmin_free_size();
}
