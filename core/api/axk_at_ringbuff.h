/**
 * @file      axk_at_ringbuff.h
 * @brief     AT 指令环形缓冲区接口定义。
 * @author    Master-Yang
 * @date      2026-07-21
 * @version   1.0.0
 *
 * 基于安信可 AT 环形缓冲区库，针对百度 RTC 项目适配。
 * 原始版权：Copyright (C) 2020-2023, Shenzhen Anxinke Technology Co., Ltd
 */

#ifndef AXK_AT_RINGBUFF_H
#define AXK_AT_RINGBUFF_H

#include "stdint.h"

#define AXK_RINGBUFF_OK        0  /* 无错误，一切正常。 */
#define AXK_RINGBUFF_ERR       -1 /* 内存不足错误。     */
#define AXK_RINGBUFF_EMPTY     -3 /* 缓冲区为空。       */
#define AXK_RINGBUFF_FULL      -4 /* 缓冲区已满。       */
#define AXK_RINGBUFF_TOO_SHORT -5

/** 环形缓冲区控制结构体。 */
typedef struct {
    uint32_t size;                /**< 缓冲区总大小（字节）。 */
    volatile uint32_t readpoint;  /**< 当前读取位置。 */
    volatile uint32_t writepoint; /**< 当前写入位置。 */
    uint8_t *buffer;              /**< 底层存储指针。 */
} axk_ring_buff_t;

/** @brief 全局 AT 指令环形缓冲区实例。
 *
 *  @retval     N/A
 *  @note       由 AT 指令解析任务与 UART 读取任务共享。
 *  @see        axk_ring_buff_init()
 */
extern axk_ring_buff_t g_axk_at_ring_buff;

/**
 * @brief 使用预分配的底层数组初始化环形缓冲区。
 *
 *  @param[in]  ring_buff  环形缓冲区结构体指针。
 *  @param[in]  buff       底层字节数组指针。
 *  @param[in]  size       底层数组大小（字节）。
 *  @return     状态码。
 *  @retval     AXK_RINGBUFF_OK        0  成功。
 *  @retval     AXK_RINGBUFF_ERR      -1  参数无效（空指针或大小为 0）。
 *  @note       底层数组的生存期必须不短于环形缓冲区。
 *  @see        axk_ring_buff_flush()
 */
int32_t axk_ring_buff_init(axk_ring_buff_t *ring_buff, uint8_t *buff, uint32_t size);

/**
 * @brief 清空（重置）环形缓冲区，丢弃所有数据。
 *
 *  @param[in]  ring_buff  环形缓冲区结构体指针。
 *  @return     状态码。
 *  @retval     AXK_RINGBUFF_OK        0  成功。
 *  @retval     AXK_RINGBUFF_ERR      -1  参数无效（空指针）。
 *  @note       将读、写指针重置为 0；不清零数据内容。
 *  @see        axk_ring_buff_init()
 */
int32_t axk_ring_buff_flush(axk_ring_buff_t *ring_buff);

/**
 * @brief 向环形缓冲区写入数据。
 *
 *  @param[in]  ring_buff  环形缓冲区结构体指针。
 *  @param[in]  buff       源数据缓冲区指针。
 *  @param[in]  len        待写入的字节数。
 *  @return     实际写入的字节数，失败时返回错误码。
 *  @retval     >=0                    成功写入的字节数。
 *  @retval     AXK_RINGBUFF_FULL      -4  缓冲区已满，未写入任何数据。
 *  @retval     AXK_RINGBUFF_ERR       -1  参数无效。
 *  @note       若缓冲区空间不足，不会发生部分写入。
 *  @see        axk_ring_buff_pop_data(), axk_ring_buff_avail()
 */
int32_t axk_ring_buff_push_data(axk_ring_buff_t *ring_buff, uint8_t *buff, uint32_t len);

/**
 * @brief 从环形缓冲区读取数据。
 *
 *  @param[in]  ring_buff  环形缓冲区结构体指针。
 *  @param[out] buff       目标缓冲区指针。
 *  @param[in]  len        待读取的字节数。
 *  @return     实际读取的字节数，失败时返回错误码。
 *  @retval     >=0                     成功读取的字节数。
 *  @retval     AXK_RINGBUFF_EMPTY     -3  缓冲区为空，未读取到数据。
 *  @retval     AXK_RINGBUFF_ERR       -1  参数无效。
 *  @note       最多读取 len 字节；若可用数据不足 len，则返回实际可读字节数。
 *  @see        axk_ring_buff_push_data(), axk_ring_buff_get_size()
 */
int32_t axk_ring_buff_pop_data(axk_ring_buff_t *ring_buff, uint8_t *buff, uint32_t len);

/**
 * @brief 获取环形缓冲区当前存储的字节数。
 *
 *  @param[in]  ring_buff  环形缓冲区结构体指针。
 *  @return     可读取的字节数。
 *  @retval     0                      缓冲区为空。
 *  @retval     >0                     缓冲区中的字节数。
 *  @note       通过 volatile 读/写指针保证线程安全。
 *  @see        axk_ring_buff_avail()
 */
uint32_t axk_ring_buff_get_size(axk_ring_buff_t *ring_buff);

/**
 * @brief 获取环形缓冲区可写入的字节数。
 *
 *  @param[in]  ring_buff  环形缓冲区结构体指针。
 *  @return     空闲空间字节数。
 *  @retval     0                      缓冲区已满。
 *  @retval     >0                     空闲空间（字节）。
 *  @note       计算公式为 总大小 - 已用大小；内联实现以提升性能。
 *  @see        axk_ring_buff_get_size(), axk_ring_buff_push_data()
 */
static inline uint32_t axk_ring_buff_avail(axk_ring_buff_t* ring_buff)
{
    return ring_buff->size - axk_ring_buff_get_size(ring_buff);
}

#endif
