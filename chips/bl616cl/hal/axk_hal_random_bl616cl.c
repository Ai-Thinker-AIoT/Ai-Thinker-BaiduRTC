/**
 * @file      axk_hal_random_bl616cl.c
 * @brief     BL616CL 随机数 HAL 实现
 * @author    Master-Yang
 * @date      2026-09-12
 * @version   1.0.0
 *
 * 实现 app/hal/api/axk_hal_random.h 契约：随机字节取自安全引擎的
 * 真随机数发生器（TRNG）。接口用于安全协商（如配网阶段 DHM 密钥材料），
 * 因此必须使用硬件熵源，不使用伪随机数发生器。
 */

#include <stddef.h>
#include <stdint.h>

#include "bflb_sec_trng.h"

#include "axk_hal_random.h"

/**
 * @brief  填充随机字节（HAL 契约）。
 *
 * 驱动内部按 32 字节批量读取并在超出时循环，任意长度均可直接传入。
 */
int axk_hal_random_fill(uint8_t *buf, size_t len)
{
    if (buf == NULL || len == 0) {
        return -1;
    }
    if (bflb_trng_readlen(buf, (uint32_t)len) != 0) {
        return -1;
    }
    return 0;
}
