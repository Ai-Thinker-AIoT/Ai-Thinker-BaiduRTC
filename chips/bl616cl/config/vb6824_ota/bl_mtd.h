/**
 * @file      bl_mtd.h
 * @brief     语音协议层 MTD 接口声明头（仅用于协议层重建）
 * @author    Master-Yang
 * @date      2026-09-16
 * @version   1.0.0
 *
 * 厂商语音协议层（fs.c）按 bl_mtd 接口读写分区。本文件只提供声明与类型，
 * 不引入 SDK 头；实现位于芯片层 glue（axk_7014_ota_glue.c）。
 */

#ifndef AXK_BL_MTD_SHIM_H
#define AXK_BL_MTD_SHIM_H

#include <stdint.h>

/* open backup partition */
#define BL_MTD_OPEN_FLAG_BACKUP   (1 << 0)
/* address is bus address */
#define BL_MTD_OPEN_FLAG_BUSADDR  (1 << 1)
#define BL_MTD_OPEN_FLAG_NONE     (0)

typedef void *bl_mtd_handle_t;

typedef struct {
    char name[16];
    unsigned int offset;
    unsigned int size;
    void *xip_addr;
} bl_mtd_info_t;

/** @brief 按分区名打开 MTD 分区。 */
int bl_mtd_open(const char *name, bl_mtd_handle_t *handle, unsigned int flags);

/** @brief 取分区信息（名称/偏移/大小）。 */
int bl_mtd_info(bl_mtd_handle_t handle, bl_mtd_info_t *info);

/** @brief 分区内偏移读取。 */
int bl_mtd_read(bl_mtd_handle_t handle, unsigned int addr, unsigned int size,
                uint8_t *data);

/** @brief 分区内偏移写入。 */
int bl_mtd_write(bl_mtd_handle_t handle, unsigned int addr, unsigned int size,
                 const uint8_t *data);

/** @brief 分区内偏移擦除。 */
int bl_mtd_erase(bl_mtd_handle_t handle, unsigned int addr, unsigned int size);

#endif /* AXK_BL_MTD_SHIM_H */
