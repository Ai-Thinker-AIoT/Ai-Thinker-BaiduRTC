/**
 * @file      axk_hal_random.h
 * @brief     应用层 HAL —— 随机数接口契约
 * @author    Master-Yang
 * @date      2026-08-28
 * @version   1.0.0
 *
 * 提供平台无关的硬件随机数（安全协商用，如 BLUFI DHM）。
 */

#ifndef AXK_HAL_RANDOM_H
#define AXK_HAL_RANDOM_H

#include <stddef.h>
#include <stdint.h>

/**
 * @brief  填充随机字节。
 * @param[out]  buf 输出缓冲（不可为 NULL）
 * @param[in]   len 字节数
 * @return  0 成功；负值错误码
 */
int axk_hal_random_fill(uint8_t *buf, size_t len);

#endif /* AXK_HAL_RANDOM_H */
