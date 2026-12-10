/**
 * @file      axk_ringbuff.h
 * @brief     应用层环形缓冲区（ABI 兼容接口）
 * @author    Master-Yang
 * @date      2026-08-24
 * @version   1.0.0
 *
 * 提供预编译库引用的环形缓冲接口（aiio_ring_buff_*）与全局实例
 * at_ring_buff_s（实例由预编译 OTA 库在 BSS 定义，本模块不重复定义）。
 *
 * 内存约束（资源受限目标，如 276KB RAM）：底层缓冲区静态分配，零动态内存。
 */

#ifndef AXK_RINGBUFF_H
#define AXK_RINGBUFF_H

#include <stdint.h>

#define AIIO_RINGBUFF_OK        0
#define AIIO_RINGBUFF_ERR       -1
#define AIIO_RINGBUFF_EMPTY     -3
#define AIIO_RINGBUFF_FULL      -4
#define AIIO_RINGBUFF_TOO_SHORT -5

/* 环形缓冲区控制结构（与预编译库 ABI 布局一致） */
typedef struct {
    uint32_t size;
    volatile uint32_t readpoint;
    volatile uint32_t writepoint;
    uint8_t *buffer;
} aiio_ring_buff_t;

/* 全局实例：由预编译 OTA 库在 BSS 定义（勿重复定义） */
extern aiio_ring_buff_t at_ring_buff_s;

/**
 * @brief  初始化环形缓冲区并绑定底层数组。
 */
int32_t aiio_ring_buff_init(aiio_ring_buff_t *ring_buff, uint8_t *buff,
                            uint32_t size);

/**
 * @brief  清空环形缓冲区。
 */
int32_t aiio_ring_buff_flush(aiio_ring_buff_t *ring_buff);

/**
 * @brief  写入数据（满则返回 FULL）。
 */
int32_t aiio_ring_buff_push_data(aiio_ring_buff_t *ring_buff, uint8_t *buff,
                                 uint32_t len);

/**
 * @brief  读取数据，返回实际读出的字节数。
 */
int32_t aiio_ring_buff_pop_data(aiio_ring_buff_t *ring_buff, uint8_t *buff,
                                uint32_t len);

/**
 * @brief  获取当前有效数据长度。
 */
uint32_t aiio_ring_buff_get_size(aiio_ring_buff_t *ring_buff);

/**
 * @brief  初始化全局环形缓冲（绑定静态底层数组），启动时调用一次。
 * @return  0 成功；负值错误码
 */
int axk_ringbuff_init(void);

#endif /* AXK_RINGBUFF_H */
