/**
 * @file      hal_boot2.h
 * @brief     语音协议层 boot2 分区接口声明头（仅用于协议层重建）
 * @author    Master-Yang
 * @date      2026-09-16
 * @version   1.0.0
 *
 * 语音协议层仅引用分区表项类型定义，分区读写一律走 bl_mtd 接口。
 */

#ifndef AXK_HAL_BOOT2_SHIM_H
#define AXK_HAL_BOOT2_SHIM_H

#include <stdint.h>

/** @brief 分区表项（字段供协议层做编译期类型检查）。 */
typedef struct {
    uint8_t type;
    uint8_t device;
    uint8_t active_index;
    uint8_t name[16];
    uint32_t address[2];
    uint32_t length[2];
    uint32_t age;
} HALPartition_Entry_Config;

#endif /* AXK_HAL_BOOT2_SHIM_H */
