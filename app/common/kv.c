/**
 * @file      kv.c
 * @brief     EasyFlash 键值存储封装实现
 * @author    Master-Yang
 * @date      2026-08-27
 * @version   1.0.0
 *
 * 类型化读写基于 EasyFlash 环境变量接口；ef_* 为预编译库 ABI 符号。
 */

#include <string.h>
#include <easyflash.h>

#include "kv.h"

/**
 * @brief 写入字节数据到 EasyFlash 环境变量。
 */
bool axk_ef_set_bytes(const char *key, uint8_t *value, int len)
{
    if (key == NULL || value == NULL || len <= 0) {
        return false;
    }
    return ef_set_env_blob(key, value, len) == EF_NO_ERR;
}

/**
 * @brief 从 EasyFlash 环境变量读取字节数据。
 */
int axk_ef_get_bytes(const char *key, uint8_t *value, int len)
{
    size_t read_len = 0;

    if (key == NULL || value == NULL || len <= 0) {
        return EF_READ_EMPTY;
    }
    /* ef_get_env_blob 返回读取字节数（0=未找到/空），不是错误码；
     * 直接返回长度，由调用方按 0 判定空值。 */
    return (int)ef_get_env_blob(key, value, (size_t)len, &read_len);
}

/**
 * @brief 删除 EasyFlash 环境变量。
 */
bool axk_ef_del_key(const char *key)
{
    if (key == NULL) {
        return false;
    }
    /* ef_del_env 返回 EfErrCode：EF_NO_ERR(0) 才是成功，不能直接当 bool 用 */
    return ef_del_env(key) == EF_NO_ERR;
}

/* ABI：预编译库调用，写入字符串 */
bool ef_set_str(const char *key, char *str)
{
    if (key == NULL || str == NULL) {
        return false;
    }
    return axk_ef_set_bytes(key, (uint8_t *)str, (int)strlen(str));
}

/* ABI：预编译库调用，读取字符串 */
bool ef_get_str(const char *key, char *str, int len)
{
    int index;

    if (key == NULL || str == NULL || len <= 0) {
        return false;
    }
    index = axk_ef_get_bytes(key, (uint8_t *)str, len - 1);
    if (index < 0 || index >= len) {
        str[0] = '\0';
        return false;
    }
    str[index] = '\0';
    return index > 0;
}

/* ABI：预编译库调用，写入 8 位无符号整型 */
bool ef_set_u8(const char *key, uint8_t value)
{
    return axk_ef_set_bytes(key, &value, (int)sizeof(value));
}

/* ABI：预编译库调用，读取 8 位无符号整型 */
bool ef_get_u8(const char *key, uint8_t *value)
{
    return axk_ef_get_bytes(key, value, (int)sizeof(*value)) ==
           (int)sizeof(*value);
}

/**
 * @brief 写入 16 位无符号整型。
 */
bool axk_ef_set_u16(const char *key, uint16_t value)
{
    uint8_t data[2];

    *(uint16_t *)data = value;
    return axk_ef_set_bytes(key, data, (int)sizeof(data));
}

/**
 * @brief 读取 16 位无符号整型。
 */
bool axk_ef_get_u16(const char *key, uint16_t *value)
{
    uint8_t data[2];

    if (value == NULL ||
        axk_ef_get_bytes(key, data, (int)sizeof(data)) != (int)sizeof(data)) {
        return false;
    }
    memcpy(value, data, 2);
    return true;
}

/**
 * @brief 写入 32 位无符号整型。
 */
bool axk_ef_set_u32(const char *key, uint32_t value)
{
    uint8_t data[4];

    *(uint32_t *)data = value;
    return axk_ef_set_bytes(key, data, (int)sizeof(data));
}

/**
 * @brief 读取 32 位无符号整型。
 */
bool axk_ef_get_u32(const char *key, uint32_t *value)
{
    uint8_t data[4];

    if (value == NULL ||
        axk_ef_get_bytes(key, data, (int)sizeof(data)) != (int)sizeof(data)) {
        return false;
    }
    memcpy(value, data, 4);
    return true;
}

/**
 * @brief 写入有符号整型。
 */
bool axk_ef_set_int(const char *key, int value)
{
    uint8_t data[4];

    *(int *)data = value;
    return axk_ef_set_bytes(key, data, (int)sizeof(data));
}

/**
 * @brief 读取有符号整型。
 */
bool axk_ef_get_int(const char *key, int *value)
{
    uint8_t data[4];

    if (value == NULL ||
        axk_ef_get_bytes(key, data, (int)sizeof(data)) != (int)sizeof(data)) {
        return false;
    }
    memcpy(value, data, 4);
    return true;
}

/**
 * @brief 写入单精度浮点型。
 */
bool axk_ef_set_float(const char *key, float value)
{
    uint8_t data[4];

    *(float *)data = value;
    return axk_ef_set_bytes(key, data, (int)sizeof(data));
}

/**
 * @brief 读取单精度浮点型。
 */
bool axk_ef_get_float(const char *key, float *value)
{
    uint8_t data[4];

    if (value == NULL ||
        axk_ef_get_bytes(key, data, (int)sizeof(data)) != (int)sizeof(data)) {
        return false;
    }
    memcpy(value, data, 4);
    return true;
}
