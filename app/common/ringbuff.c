/**
 * @file      ringbuff.c
 * @brief     应用层环形缓冲区实现（ABI 兼容接口）
 * @author    Master-Yang
 * @date      2026-08-24
 * @version   1.0.0
 *
 * 实现预编译库引用的环形缓冲接口。全局实例 at_ring_buff_s 由预编译
 * OTA 库在 BSS 定义，本模块只提供操作函数与静态底层缓冲区。
 *
 * 注：该接口按安信可 AT 环形缓冲实现语义保留（写指针先移动后写入、
 * 满判定为 writepoint+1 == readpoint），与预编译库的调用约定一致，
 * 不可随意改写。
 */

#include <string.h>

#include "axk_config.h"
#include "axk_ringbuff.h"

/* 底层数组大小取值见 core/api/axk_config.h（AXK_RINGBUFF_BUF_SIZE） */

/* 全局实例：由预编译 OTA 库在 BSS 定义（勿重复定义） */
extern aiio_ring_buff_t at_ring_buff_s;

/* 底层静态缓冲区 */
static uint8_t s_ring_buf[AXK_RINGBUFF_BUF_SIZE];

/**
 * @brief 初始化环形缓冲：绑定缓冲区并清零（ABI：预编译库调用）。
 */
int32_t aiio_ring_buff_init(aiio_ring_buff_t *ring_buff, uint8_t *buff,
                            uint32_t size)
{
    if (ring_buff == NULL || buff == NULL || size == 0) {
        return AIIO_RINGBUFF_ERR;
    }
    ring_buff->buffer = buff;
    ring_buff->size = size;
    ring_buff->readpoint = 0;
    ring_buff->writepoint = 0;
    memset(ring_buff->buffer, 0, ring_buff->size);
    return AIIO_RINGBUFF_OK;
}

/**
 * @brief 清空环形缓冲（ABI：预编译库调用）。
 */
int32_t aiio_ring_buff_flush(aiio_ring_buff_t *ring_buff)
{
    if (ring_buff == NULL || ring_buff->buffer == NULL) {
        return AIIO_RINGBUFF_ERR;
    }
    ring_buff->readpoint = 0;
    ring_buff->writepoint = 0;
    memset(ring_buff->buffer, 0, ring_buff->size);
    return AIIO_RINGBUFF_OK;
}

/**
 * @brief 写入数据（ABI：预编译库调用），满则返回 FULL。
 */
int32_t aiio_ring_buff_push_data(aiio_ring_buff_t *ring_buff, uint8_t *buff,
                                 uint32_t len)
{
    uint32_t i;

    if (ring_buff == NULL || buff == NULL || ring_buff->buffer == NULL) {
        return AIIO_RINGBUFF_ERR;
    }
    if (len > ring_buff->size) {
        return AIIO_RINGBUFF_TOO_SHORT;
    }

    for (i = 0; i < len; i++) {
        if (((ring_buff->writepoint + 1) % ring_buff->size) ==
            ring_buff->readpoint) {
            return AIIO_RINGBUFF_FULL;
        }
        if (ring_buff->writepoint < (ring_buff->size - 1)) {
            ring_buff->writepoint++;
        } else {
            ring_buff->writepoint = 0;
        }
        ring_buff->buffer[ring_buff->writepoint] = buff[i];
    }
    return AIIO_RINGBUFF_OK;
}

/**
 * @brief 读取数据（ABI：预编译库调用），返回实际读出的字节数。
 */
int32_t aiio_ring_buff_pop_data(aiio_ring_buff_t *ring_buff, uint8_t *buff,
                                uint32_t len)
{
    uint32_t i;

    if (ring_buff == NULL || buff == NULL || ring_buff->buffer == NULL) {
        return AIIO_RINGBUFF_ERR;
    }
    if (len > ring_buff->size) {
        return AIIO_RINGBUFF_TOO_SHORT;
    }

    /* 越界检查：索引若被并发破坏则复位 */
    if (ring_buff->readpoint >= ring_buff->size ||
        ring_buff->writepoint >= ring_buff->size) {
        ring_buff->readpoint = 0;
        ring_buff->writepoint = 0;
        return 0;
    }

    for (i = 0; i < len; i++) {
        if (ring_buff->writepoint == ring_buff->readpoint) {
            break;
        }
        if (ring_buff->readpoint == (ring_buff->size - 1)) {
            ring_buff->readpoint = 0;
        } else {
            ring_buff->readpoint++;
        }
        buff[i] = ring_buff->buffer[ring_buff->readpoint];
    }
    return (int32_t)i;
}

/**
 * @brief 获取有效数据长度（ABI：预编译库调用）。
 */
uint32_t aiio_ring_buff_get_size(aiio_ring_buff_t *ring_buff)
{
    if (ring_buff == NULL || ring_buff->buffer == NULL) {
        return 0;
    }
    if (ring_buff->writepoint >= ring_buff->size ||
        ring_buff->readpoint >= ring_buff->size) {
        /* 索引被破坏，复位 */
        ring_buff->readpoint = 0;
        ring_buff->writepoint = 0;
        return 0;
    }
    if (ring_buff->writepoint == ring_buff->readpoint) {
        return 0;
    }
    if (ring_buff->writepoint > ring_buff->readpoint) {
        return ring_buff->writepoint - ring_buff->readpoint;
    }
    return ring_buff->size - (ring_buff->readpoint - ring_buff->writepoint);
}

/**
 * @brief 初始化全局环形缓冲（绑定静态底层数组）。
 */
int axk_ringbuff_init(void)
{
    return aiio_ring_buff_init(&at_ring_buff_s, s_ring_buf,
                               AXK_RINGBUFF_BUF_SIZE);
}
