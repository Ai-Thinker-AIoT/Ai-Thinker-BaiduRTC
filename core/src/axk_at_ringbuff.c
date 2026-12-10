/**
 * @file      axk_at_ringbuff.c
 * @brief    AT 指令环形缓冲区实现。
 * @author    Master-Yang
 * @date      2026-07-21
 * @version   1.0.0
 *
 * 基于安信可 AT 环形缓冲区库，针对百度 RTC 项目适配。
 * Original: Copyright (C) 2020-2023, Shenzhen Anxinke Technology Co., Ltd
 */

#include <string.h>

#include "axk_pal/axk_pal.h"

#include "axk_at_ringbuff.h"

// 使用提供的缓冲区初始化环形缓冲区。
int32_t axk_ring_buff_init(axk_ring_buff_t *ring_buff, uint8_t *buff, uint32_t size)
{
    ring_buff->buffer     = buff;
    ring_buff->size       = size;
    ring_buff->readpoint  = 0;
    ring_buff->writepoint = 0;
    memset(ring_buff->buffer, 0, ring_buff->size);

    return AXK_RINGBUFF_OK;
}

// 将环形缓冲区重置为空状态。
int32_t axk_ring_buff_flush(axk_ring_buff_t *ring_buff)
{
    ring_buff->readpoint  = 0;
    ring_buff->writepoint = 0;
    memset(ring_buff->buffer, 0, ring_buff->size);

    return AXK_RINGBUFF_OK;
}

// 将数据写入环形缓冲区。
int32_t axk_ring_buff_push_data(axk_ring_buff_t *ring_buff, uint8_t *buff, uint32_t len)
{
    int i;

    if (len > ring_buff->size) {
        return AXK_RINGBUFF_TOO_SHORT;
    }

    for (i = 0; i < len; i++) {
        if (((ring_buff->writepoint + 1) % ring_buff->size) == ring_buff->readpoint) {
            return AXK_RINGBUFF_FULL;
        } else {
            if (ring_buff->writepoint < (ring_buff->size - 1)) {
                ring_buff->writepoint++;
            } else {
                ring_buff->writepoint = 0;
            }
            ring_buff->buffer[ring_buff->writepoint] = buff[i];
        }
    }

    return AXK_RINGBUFF_OK;
}

// 从环形缓冲区取出数据。
int32_t axk_ring_buff_pop_data(axk_ring_buff_t *ring_buff, uint8_t *buff, uint32_t len)
{
    int i;

    if (len > ring_buff->size) {
        return AXK_RINGBUFF_TOO_SHORT;
    }

    /* 边界检查：若索引因中断竞争而损坏，则重置 */
    if (ring_buff->readpoint >= ring_buff->size ||
        ring_buff->writepoint >= ring_buff->size) {
        ring_buff->readpoint = 0;
        ring_buff->writepoint = 0;
        return 0;
    }

    for (i = 0; i < len; i++) {
        if (ring_buff->writepoint == ring_buff->readpoint) {
            break;
        } else {
            if (ring_buff->readpoint == (ring_buff->size - 1)) {
                ring_buff->readpoint = 0;
            } else {
                ring_buff->readpoint++;
            }
            buff[i] = ring_buff->buffer[ring_buff->readpoint];
        }
    }

    return i;
}

// 获取环形缓冲区中可读取的字节数。
uint32_t axk_ring_buff_get_size(axk_ring_buff_t *ring_buff)
{
    if (ring_buff->writepoint >= ring_buff->size ||
        ring_buff->readpoint >= ring_buff->size) {
        /* 索引损坏，重置 */
        ring_buff->readpoint = 0;
        ring_buff->writepoint = 0;
        return 0;
    }

    if (ring_buff->writepoint == ring_buff->readpoint) {
        return 0;
    }

    if (ring_buff->writepoint > ring_buff->readpoint)
        return ring_buff->writepoint - ring_buff->readpoint;
    else
        return ring_buff->size - (ring_buff->readpoint - ring_buff->writepoint);
}
