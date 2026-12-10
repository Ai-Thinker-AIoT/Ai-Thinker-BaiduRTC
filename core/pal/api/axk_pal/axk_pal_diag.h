/**
 * @file      axk_pal_diag.h
 * @brief     平台诊断打点抽象接口：运行时指标写入平台诊断区。
 */
#ifndef AXK_PAL_DIAG_H
#define AXK_PAL_DIAG_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 写入平台诊断区指定槽位。
 *
 *  @param[in]  slot   槽位索引。
 *  @param[in]  value  要写入的值。
 *  @return     N/A
 *  @retval     N/A
 *  @note       由平台实现决定；参考实现写入 RETRAM(0x40010100)，无该能力的平台可空实现。
 *  @see        axk_pal_diag_get()
 */
void axk_pal_diag_set(uint32_t slot, uint32_t value);

/**
 * @brief 读取平台诊断区指定槽位。
 *
 *  @param[in]  slot  槽位索引。
 *  @return     槽位当前值。
 *  @retval     0    未初始化或无数据。
 *  @note       由平台实现决定；参考实现读取 RETRAM(0x40010100)，无该能力的平台返回 0。
 *  @see        axk_pal_diag_set()
 */
uint32_t axk_pal_diag_get(uint32_t slot);

#ifdef __cplusplus
}
#endif

#endif /* AXK_PAL_DIAG_H */
