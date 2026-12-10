/**
 * @file      axk_hal_flash_bl616cl.c
 * @brief     BL616CL Flash 分区 / OTA 启动槽 HAL 实现
 * @author    Master-Yang
 * @date      2026-09-12
 * @version   1.0.0
 *
 * 实现 app/hal/api/axk_hal_flash.h 契约：
 * - 分区以分区表名称标识（如 "FW"），find 返回该分区当前活动槽的绝对偏移与大小；
 * - erase/write/read 接受绝对偏移，内部解析为分区内相对地址后交给 MTD 层；
 * - set_boot_partition 翻转 OTA 分区（"FW"）的活动槽，供升级后切换启动目标。
 *
 * 分区表由 boot2 组件在首次使用时从 Flash 载入内存，所有分区查询都基于该内存副本。
 */

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "bflb_boot2.h"
#include "bflb_mtd.h"

#include "axk_hal_flash.h"

/* 已打开分区注册表上限 */
#define AXK_HAL_FLASH_PART_MAX 4

/* 已打开分区项 */
typedef struct {
    char              name[AXK_HAL_FLASH_PART_NAME_MAX_LEN]; /* 分区名 */
    bflb_mtd_handle_t handle;  /* MTD 句柄 */
    uint32_t          offset;  /* 分区绝对偏移 */
    uint32_t          size;    /* 分区大小 */
} flash_part_entry_t;

static flash_part_entry_t s_part_tbl[AXK_HAL_FLASH_PART_MAX];
static int s_part_count;
static bool s_mtd_ready;

// 首次使用时载入分区表（boot2 组件从 Flash 读取到内存副本）。
static void flash_mtd_prepare(void)
{
    if (!s_mtd_ready) {
        bflb_mtd_init();
        s_mtd_ready = true;
    }
}

// 在已打开分区注册表中按名称查找。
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

// 按绝对偏移解析所属分区，返回分区内相对地址。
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
 * @brief  按名称查询分区信息（HAL 契约）。
 */
int axk_hal_flash_find(const char *name, axk_hal_flash_part_t *part)
{
    flash_part_entry_t *ent;
    bflb_mtd_info_t info;
    bflb_mtd_handle_t handle;

    if (name == NULL || part == NULL ||
        strlen(name) >= AXK_HAL_FLASH_PART_NAME_MAX_LEN) {
        return -1;
    }

    ent = part_find_registered(name);
    if (ent == NULL) {
        if (s_part_count >= AXK_HAL_FLASH_PART_MAX) {
            return -1;
        }
        flash_mtd_prepare();
        if (bflb_mtd_open(name, &handle, BFLB_MTD_OPEN_FLAG_NONE) != 0) {
            return -1;
        }
        if (bflb_mtd_info(handle, &info) != 0) {
            bflb_mtd_close(handle);
            return -1;
        }
        ent = &s_part_tbl[s_part_count];
        memset(ent, 0, sizeof(*ent));
        memcpy(ent->name, name, strlen(name));
        ent->handle = handle;
        ent->offset = info.offset;
        ent->size = info.size;
        s_part_count++;
    }

    memset(part, 0, sizeof(*part));
    memcpy(part->name, ent->name, strlen(ent->name));
    part->offset = ent->offset;
    part->size = ent->size;
    return 0;
}

/**
 * @brief  擦除 flash 指定区间（HAL 契约）。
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
    return bflb_mtd_erase(ent->handle, rel, size);
}

/**
 * @brief  向 flash 指定偏移写入数据（HAL 契约）。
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
    return bflb_mtd_write(ent->handle, rel, len, data);
}

/**
 * @brief  从 flash 指定偏移读取数据（HAL 契约）。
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
    return bflb_mtd_read(ent->handle, rel, len, buf);
}

/**
 * @brief  切换 OTA 启动分区（HAL 契约）。
 *
 * 分区表条目记录两个固件槽与当前活动槽，更新接口内部翻转活动槽并递增
 * 条目版本号。
 */
int axk_hal_flash_set_boot_partition(const char *name)
{
    bflb_partition_config_t pt_entry;

    if (name == NULL ||
        strcmp(name, BFLB_MTD_PARTITION_NAME_FW_DEFAULT) != 0) {
        return -1;
    }
    flash_mtd_prepare();
    if (bflb_boot2_get_active_entries(BOOT2_PARTITION_TYPE_FW, &pt_entry) != 0) {
        return -1;
    }
    return (bflb_boot2_update_ptable(&pt_entry) == 0) ? 0 : -1;
}
