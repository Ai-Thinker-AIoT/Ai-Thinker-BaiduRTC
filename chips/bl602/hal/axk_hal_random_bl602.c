/**
 * @file      axk_hal_random_bl602.c
 * @brief     BL602 随机数 HAL 实现
 * @author    Master-Yang
 * @date      2026-08-28
 * @version   1.0.0
 *
 * 基于 BL602 硬件随机数发生器（hosal RNG）。
 */

#include <stdint.h>
#include <string.h>

#include <hosal_rng.h>

#include "axk_hal_random.h"

/**
 * @brief 填充随机字节。
 */
int axk_hal_random_fill(uint8_t *buf, size_t len)
{
    size_t off = 0;

    if (buf == NULL || len == 0) {
        return -1;
    }
    while (off < len) {
        uint32_t word = 0;
        size_t n = (len - off < sizeof(word)) ? (len - off) : sizeof(word);

        if (hosal_random_num_read(&word, sizeof(word)) != 0) {
            return -1;
        }
        memcpy(buf + off, &word, n);
        off += n;
    }
    return 0;
}
