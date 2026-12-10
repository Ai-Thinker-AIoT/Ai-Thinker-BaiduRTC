/**
 * @file      axk_pal_wdt.h
 * @brief     看门狗定时器平台抽象层。
 * @author    Master-Yang
 * @date      2026-07-21
 * @version   1.0.0
 */

#ifndef AXK_PAL_WDT_H
#define AXK_PAL_WDT_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief 喂狗（重置）硬件看门狗定时器，防止系统复位。
 *
 *  @return     N/A。
 *  @retval     N/A。
 *  @note       必须以小于所配置 WDT 超时时间的固定周期调用。
 *  @see        N/A。
 */
void axk_pal_wdt_feed(void);

/** @brief 初始化硬件看门狗定时器。
 *
 *  @param[in]  timeout_ms  看门狗超时时间（毫秒）。
 *  @return     返回操作状态。
 *  @retval     0    成功。
 *  @retval     非 0 失败。
 *  @note       需在调度器运行前调用一次；之后以小于超时时间的周期调用
 *              axk_pal_wdt_feed()。
 *  @see        axk_pal_wdt_feed()
 */
int axk_pal_wdt_init(uint32_t timeout_ms);

#ifdef __cplusplus
}
#endif

#endif /* AXK_PAL_WDT_H */
