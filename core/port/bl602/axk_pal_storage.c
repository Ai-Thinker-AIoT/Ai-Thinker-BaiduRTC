/**
 * @file      axk_pal_storage.c
 * @brief     BL602 键值存储 PAL — 基于 EasyFlash 后端。
 * @author    Master-Yang
 * @date      2026-07-21
 * @version   1.0.0
 */

#include <string.h>

#include "easyflash.h"

#include "axk_pal/axk_pal_storage.h"

/* EasyFlash 成功时返回 EF_NO_ERR（0），失败时返回非零值。 */

// 将字符串值存入持久化键值存储。
int axk_pal_kv_set_str(const char *key, const char *value)
{
    return (ef_set_env(key, value) == EF_NO_ERR) ? 0 : -1;
}

// 从持久化键值存储中读取字符串值。
int axk_pal_kv_get_str(const char *key, char *value, size_t value_size)
{
    char *env = ef_get_env(key);
    if (env == NULL) {
        return -1;
    }
    strncpy(value, env, value_size - 1);
    value[value_size - 1] = '\0';
    return 0;
}

// 将二进制数据存入持久化键值存储。
int axk_pal_kv_set_bytes(const char *key, const void *data, size_t len)
{
    return (ef_set_env_blob(key, data, len) == EF_NO_ERR) ? 0 : -1;
}

// 从持久化键值存储中读取二进制数据。
int axk_pal_kv_get_bytes(const char *key, void *data, size_t *data_size)
{
    size_t ret = ef_get_env_blob(key, data, *data_size, NULL);
    if (ret == 0) {
        return -1;
    }
    *data_size = ret;
    return 0;
}

// 将无符号 8 位整数存入持久化键值存储。
int axk_pal_kv_set_u8(const char *key, uint8_t value)
{
    return (ef_set_env_blob(key, &value, 1) == EF_NO_ERR) ? 0 : -1;
}

// 从持久化键值存储中读取无符号 8 位整数。
int axk_pal_kv_get_u8(const char *key, uint8_t *value)
{
    size_t ret = ef_get_env_blob(key, value, 1, NULL);
    return (ret == 1) ? 0 : -1;
}

// 将无符号 32 位整数存入持久化键值存储。
int axk_pal_kv_set_u32(const char *key, uint32_t value)
{
    return (ef_set_env_blob(key, &value, 4) == EF_NO_ERR) ? 0 : -1;
}

// 从持久化键值存储中读取无符号 32 位整数。
int axk_pal_kv_get_u32(const char *key, uint32_t *value)
{
    size_t ret = ef_get_env_blob(key, value, 4, NULL);
    return (ret == 4) ? 0 : -1;
}

// 清空全部键值：EasyFlash 格式化为默认环境（含 boot_times 默认项）。
int axk_pal_kv_clear_all(void)
{
    return (ef_env_set_default() == EF_NO_ERR) ? 0 : -1;
}

// BL602 没有厂商 AT demo 遗留键，无需清理。
int axk_pal_kv_cleanup_legacy(void)
{
    return 0;
}
