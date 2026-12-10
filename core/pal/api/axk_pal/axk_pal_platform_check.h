/**
 * @file      axk_pal_platform_check.h
 * @brief     平台配置宏的编译期校验。
 * @author    Master-Yang
 * @date      2026-07-21
 * @version   1.0.0
 */

#ifndef AXK_PAL_PLATFORM_CHECK_H
#define AXK_PAL_PLATFORM_CHECK_H

#ifndef AXK_RTOS_FREERTOS
#define AXK_RTOS_FREERTOS  1
#endif

#ifndef AXK_RTOS_RTT
#define AXK_RTOS_RTT       2
#endif

#ifndef AXK_RTOS_NONE
#define AXK_RTOS_NONE      0
#endif

/* Backward Compat: BRTC_USE_METHOD_2 → AXK_USE_METHOD_2 (before validation) */
#if defined(BRTC_USE_METHOD_2) && !defined(AXK_USE_METHOD_2)
#define AXK_USE_METHOD_2  BRTC_USE_METHOD_2
#endif

/* Required: AXK_USE_METHOD_2 */
#ifndef AXK_USE_METHOD_2
#error "[PLATFORM] AXK_USE_METHOD_2 is not defined. " \
       "Set -DAXK_USE_METHOD_2=1 for AK/SK (BL602/VB6824) " \
       "or -DAXK_USE_METHOD_2=0 for instance_id+token."
#endif

#if AXK_USE_METHOD_2 != 0 && AXK_USE_METHOD_2 != 1
#error "[PLATFORM] AXK_USE_METHOD_2 must be 0 or 1"
#endif

/* Required: AXK_RTOS_TYPE */
#ifndef AXK_RTOS_TYPE
#error "[PLATFORM] AXK_RTOS_TYPE is not defined. " \
       "Set -DAXK_RTOS_TYPE=AXK_RTOS_FREERTOS (or AXK_RTOS_RTT, AXK_RTOS_NONE)."
#endif

#if AXK_RTOS_TYPE != AXK_RTOS_FREERTOS && \
    AXK_RTOS_TYPE != AXK_RTOS_RTT && \
    AXK_RTOS_TYPE != AXK_RTOS_NONE
#error "[PLATFORM] AXK_RTOS_TYPE must be AXK_RTOS_FREERTOS, AXK_RTOS_RTT, or AXK_RTOS_NONE"
#endif

/* Derived: Log Mutex */
#ifndef AXK_LOG_MUTEX_ENABLE
#if AXK_RTOS_TYPE != AXK_RTOS_NONE
#define AXK_LOG_MUTEX_ENABLE 1
#else
#define AXK_LOG_MUTEX_ENABLE 0
#endif
#endif

/* Backward Compat: BRTC_USE_METHOD_2 ← AXK_USE_METHOD_2 (bidirectional) */
#ifndef BRTC_USE_METHOD_2
#define BRTC_USE_METHOD_2  AXK_USE_METHOD_2
#endif

#endif /* AXK_PAL_PLATFORM_CHECK_H */
