/**
 * @file      axk_hal_flash_bl602.c
 * @brief     BL602 Flash 分区/OTA HAL 实现
 * @author    Master-Yang
 * @date      2026-08-24
 * @version   1.0.0
 *
 * 实现 app/hal/api/axk_hal_flash.h 契约：
 * - 分区以 FDT 分区名标识（如 "FW"），find 返回分区绝对偏移与大小；
 * - erase/write/read 接受绝对偏移，内部通过已注册分区表解析为
 *   bl_mtd 分区内相对地址；
 * - set_boot_partition 切换 OTA 启动槽（boot2 分区表 activeIndex）。
 *
 * 说明：BL602 的预编译 OTA 库自带分区实现（ota_hal.o），本层是独立的
 * 公开契约实现，供 app/ota 使用，不与库内符号冲突。
 */

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <bl_mtd.h>
#include <hal_boot2.h>

#include "axk_hal_flash.h"

/* 已打开分区注册表上限 */
#define AXK_HAL_FLASH_PART_MAX 4

/* 已打开分区项 */
typedef struct {
    char            name[AXK_HAL_FLASH_PART_NAME_MAX_LEN]; /* 分区名 */
    bl_mtd_handle_t handle;  /* bl_mtd 句柄 */
    uint32_t        offset;  /* 分区绝对偏移 */
    uint32_t        size;    /* 分区大小 */
} flash_part_entry_t;

static flash_part_entry_t s_part_tbl[AXK_HAL_FLASH_PART_MAX];
static int s_part_count = 0;

/**
 * @brief 在注册表中查找分区。
 */
static flash_part_entry_t *part_find_registered(const char *name)
{
    int i;

    for (i = 0; i < s_part_count; i++) {
        if (strcmp(s_part_tbl[i].name, name) == 0) {
            return &s_part_tbl[i];
        }
    }
    return NULL;
}

/**
 * @brief 按绝对偏移解析所属分区，返回分区内相对地址。
 */
static flash_part_entry_t *part_resolve(uint32_t offset, uint32_t len,
                                        uint32_t *rel)
{
    int i;

    for (i = 0; i < s_part_count; i++) {
        if (offset >= s_part_tbl[i].offset &&
            offset + len <= s_part_tbl[i].offset + s_part_tbl[i].size) {
            *rel = offset - s_part_tbl[i].offset;
            return &s_part_tbl[i];
        }
    }
    return NULL;
}

/**
 * @brief 按名称查询分区信息（HAL 契约）。
 */
int axk_hal_flash_find(const char *name, axk_hal_flash_part_t *part)
{
    flash_part_entry_t *ent;
    bl_mtd_info_t info;
    bl_mtd_handle_t handle;

    if (name == NULL || part == NULL) {
        return -1;
    }

    ent = part_find_registered(name);
    if (ent == NULL) {
        if (s_part_count >= AXK_HAL_FLASH_PART_MAX) {
            return -1;
        }
        if (bl_mtd_open(name, &handle, BL_MTD_OPEN_FLAG_NONE) != 0) {
            return -1;
        }
        if (bl_mtd_info(handle, &info) != 0) {
            bl_mtd_close(handle);
            return -1;
        }
        ent = &s_part_tbl[s_part_count];
        memset(ent, 0, sizeof(*ent));
        snprintf(ent->name, sizeof(ent->name), "%s", name);
        ent->handle = handle;
        ent->offset = info.offset;
        ent->size = info.size;
        s_part_count++;
    }

    memset(part, 0, sizeof(*part));
    strncpy(part->name, ent->name, sizeof(part->name) - 1);
    part->offset = ent->offset;
    part->size = ent->size;
    return 0;
}

/**
 * @brief 擦除 flash 指定区间（HAL 契约）。
 */
int axk_hal_flash_erase(uint32_t offset, uint32_t size)
{
    flash_part_entry_t *ent;
    uint32_t rel;

    if (size == 0) {
        return -1;
    }
    ent = part_resolve(offset, size, &rel);
    if (ent == NULL) {
        return -1;
    }
    return bl_mtd_erase(ent->handle, rel, size);
}

/**
 * @brief 向 flash 指定偏移写入数据（HAL 契约）。
 */
int axk_hal_flash_write(uint32_t offset, const uint8_t *data, uint32_t len)
{
    flash_part_entry_t *ent;
    uint32_t rel;

    if (data == NULL || len == 0) {
        return -1;
    }
    ent = part_resolve(offset, len, &rel);
    if (ent == NULL) {
        return -1;
    }
    return bl_mtd_write(ent->handle, rel, len, data);
}

/**
 * @brief 从 flash 指定偏移读取数据（HAL 契约）。
 */
int axk_hal_flash_read(uint32_t offset, uint8_t *buf, uint32_t len)
{
    flash_part_entry_t *ent;
    uint32_t rel;

    if (buf == NULL || len == 0) {
        return -1;
    }
    ent = part_resolve(offset, len, &rel);
    if (ent == NULL) {
        return -1;
    }
    return bl_mtd_read(ent->handle, rel, len, buf);
}

/**
 * @brief 切换 OTA 启动分区（HAL 契约）。
 *
 * 当前仅支持固件分区（"FW"）的双槽切换：取当前活动项并调用
 * boot2 更新（内部翻转 activeIndex）。
 */
int axk_hal_flash_set_boot_partition(const char *name)
{
    HALPartition_Entry_Config ptEntry;

    if (name == NULL ||
        strcmp(name, BL_MTD_PARTITION_NAME_FW_DEFAULT) != 0) {
        return -1;
    }
    if (hal_boot2_get_active_entries(BOOT2_PARTITION_TYPE_FW, &ptEntry) != 0) {
        return -1;
    }
    return hal_boot2_update_ptable(&ptEntry);
}
