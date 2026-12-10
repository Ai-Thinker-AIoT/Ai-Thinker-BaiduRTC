/**
 * @file      axk_hal_flash.h
 * @brief     应用层 HAL —— Flash 分区/OTA 接口契约
 * @author    Master-Yang
 * @date      2026-08-21
 * @version   1.0.0
 *
 * 设计原则：
 * - 本接口只覆盖分区/OTA 操作；KV 持久化由核心库 axk_pal_storage 提供。
 * - 分区以名称标识，调用方不感知芯片分区布局。
 * - 写入按 offset 流式、擦除独立，由调用方编排（对齐预编译 OTA 库
 *   f_write / f_erase 回调模型）。
 * - 重启归 axk_hal_boot，本接口不含 reboot。
 * - 返回值约定：0 = 成功，负值 = 错误码。
 */

#ifndef AXK_HAL_FLASH_H
#define AXK_HAL_FLASH_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* 分区名最大长度（含结尾 '\0'） */
#define AXK_HAL_FLASH_PART_NAME_MAX_LEN 16

/* 分区信息（由芯片层查分区表填充） */
typedef struct {
    char     name[AXK_HAL_FLASH_PART_NAME_MAX_LEN]; /* 分区名，如 "fw" */
    uint32_t offset;  /* 分区在 flash 中的起始偏移 */
    uint32_t size;    /* 分区大小（字节） */
} axk_hal_flash_part_t;

/**
 * @brief  按名称查询分区信息。
 * @param[in]   name 分区名（不可为 NULL）
 * @param[out]  part 分区信息（不可为 NULL）
 * @return  0 成功；负值错误码（如分区不存在）
 */
int axk_hal_flash_find(const char *name, axk_hal_flash_part_t *part);

/**
 * @brief  擦除 flash 指定区间（以扇区为单位，实现方保证对齐处理）。
 * @param[in]  offset 起始偏移
 * @param[in]  size   长度（字节）
 * @return  0 成功；负值错误码
 */
int axk_hal_flash_erase(uint32_t offset, uint32_t size);

/**
 * @brief  向 flash 指定偏移写入数据（流式，调用方需先擦除）。
 * @param[in]  offset 目标偏移
 * @param[in]  data   数据（不可为 NULL）
 * @param[in]  len    数据长度
 * @return  0 成功；负值错误码
 */
int axk_hal_flash_write(uint32_t offset, const uint8_t *data, uint32_t len);

/**
 * @brief  从 flash 指定偏移读取数据。
 * @param[in]   offset 起始偏移
 * @param[out]  buf    缓冲区（不可为 NULL）
 * @param[in]   len    读取长度
 * @return  0 成功；负值错误码
 */
int axk_hal_flash_read(uint32_t offset, uint8_t *buf, uint32_t len);

/**
 * @brief  切换 OTA 启动分区。
 * @param[in]  name 目标分区名（不可为 NULL）
 * @return  0 成功；负值错误码
 */
int axk_hal_flash_set_boot_partition(const char *name);

#endif /* AXK_HAL_FLASH_H */
