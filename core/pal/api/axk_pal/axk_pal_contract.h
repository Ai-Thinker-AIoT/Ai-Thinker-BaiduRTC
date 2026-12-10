/**
 * @file      axk_pal_contract.h
 * @brief     PAL 函数调用的返回值契约宏。
 * @author    Master-Yang
 * @date      2026-07-21
 * @version   1.0.0
 */

#ifndef AXK_PAL_CONTRACT_H
#define AXK_PAL_CONTRACT_H

#include <stdio.h>

#ifndef AXK_LOGE
#define AXK_LOGE(fmt, ...) ((void)0)
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef int axk_ret_t;

#define AXK_RET_CHECK(call)                                         \
    do {                                                            \
        axk_ret_t _axk_ret = (call);                                \
        if (_axk_ret != 0) {                                        \
            AXK_LOGE("[CONTRACT] FAIL: %s = %d @ %s:%d\n",         \
                     #call, _axk_ret, __FILE__, __LINE__);          \
            return -1;                                              \
        }                                                           \
    } while (0)

#define AXK_MUTEX_LOCK_OR_RETURN(handle, timeout)                   \
    do {                                                            \
        if (axk_mutex_lock((handle), (timeout)) != 0) {             \
            AXK_LOGE("[CONTRACT] Mutex lock FAIL: %s @ %s:%d\n",    \
                     #handle, __FILE__, __LINE__);                   \
            return -1;                                              \
        }                                                           \
    } while (0)

#define AXK_MUTEX_TRY_OR_SKIP(handle, timeout)                      \
    (axk_mutex_lock((handle), (timeout)) == 0)

#define AXK_CHECK_RANGE(val, min, max)                              \
    do {                                                            \
        if ((val) < (min) || (val) > (max)) {                       \
            AXK_LOGE("[CONTRACT] Range FAIL: %s=%d not in [%d,%d] " \
                     "@ %s:%d\n",                                   \
                     #val, (int)(val), (int)(min), (int)(max),      \
                     __FILE__, __LINE__);                            \
            return -1;                                              \
        }                                                           \
    } while (0)

#define AXK_CHECK_NOT_NULL(ptr)                                     \
    do {                                                            \
        if ((ptr) == NULL) {                                        \
            AXK_LOGE("[CONTRACT] NULL pointer: %s @ %s:%d\n",      \
                     #ptr, __FILE__, __LINE__);                      \
            return -1;                                              \
        }                                                           \
    } while (0)

#ifdef __cplusplus
}
#endif

#endif /* AXK_PAL_CONTRACT_H */
