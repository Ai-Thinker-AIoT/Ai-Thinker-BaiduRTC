/**
 * @file      easyflash_common.h
 * @brief     KV 接口声明头（仅用于语音协议层重建）
 * @author    Master-Yang
 * @date      2026-09-16
 * @version   1.0.0
 *
 * 语音协议层以 KV 记录升级失败次数与失败镜像 MD5。本芯片的 KV 实现由应用层
 * 提供（app/common/kv.c），本文件提供声明与键名；键名属协议层数据格式，不得改写。
 */

#ifndef AXK_EASYFLASH_COMMON_SHIM_H
#define AXK_EASYFLASH_COMMON_SHIM_H

#include <stdbool.h>
#include <stdint.h>

/* 升级失败次数 / 最近一次失败镜像 MD5 */
#define _ota_err_count  "_ota_err_count"
#define _err_md5        "_err_md5"

/** @brief 写 8 位 KV。 */
bool ef_set_u8(const char *key, uint8_t value);

/** @brief 读 8 位 KV。 */
bool ef_get_u8(const char *key, uint8_t *value);

/** @brief 写字符串 KV。 */
bool ef_set_str(const char *key, char *str);

/** @brief 读字符串 KV。 */
bool ef_get_str(const char *key, char *str, int len);

#endif /* AXK_EASYFLASH_COMMON_SHIM_H */
