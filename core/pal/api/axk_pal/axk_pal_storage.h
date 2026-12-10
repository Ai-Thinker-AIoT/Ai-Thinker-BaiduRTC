/**
 * @file      axk_pal_storage.h
 * @brief     键值存储平台抽象层。
 * @author    Master-Yang
 * @date      2026-07-21
 * @version   1.0.0
 */

#ifndef AXK_PAL_STORAGE_H
#define AXK_PAL_STORAGE_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief 将空字符结尾的字符串存入持久化键值存储。
 *
 *  @param[in] key    唯一键名。
 *  @param[in] value  待存储的空字符结尾字符串。
 *  @return     返回操作状态。
 *  @retval     0    成功。
 *  @retval     -1   失败。
 *  @note       N/A。
 *  @see        axk_pal_kv_get_str()
 */
int axk_pal_kv_set_str(const char *key, const char *value);

/** @brief 从持久化键值存储读取字符串。
 *
 *  @param[in]  key         待读取的键名。
 *  @param[out] value       字符串输出缓冲区。
 *  @param[in]  value_size  输出缓冲区大小。
 *  @return     返回操作状态。
 *  @retval     0    成功。
 *  @retval     -1   键不存在或缓冲区太小。
 *  @note       N/A。
 *  @see        axk_pal_kv_set_str()
 */
int axk_pal_kv_get_str(const char *key, char *value, size_t value_size);

/** @brief 将二进制数据存入持久化键值存储。
 *
 *  @param[in] key   唯一键名。
 *  @param[in] data  二进制数据缓冲区。
 *  @param[in] len   数据长度（字节）。
 *  @return     返回操作状态。
 *  @retval     0    成功。
 *  @retval     -1   失败。
 *  @note       N/A。
 *  @see        axk_pal_kv_get_bytes()
 */
int axk_pal_kv_set_bytes(const char *key, const void *data, size_t len);

/** @brief 从持久化键值存储读取二进制数据。
 *
 *  @param[in]     key        待读取的键名。
 *  @param[out]    data       二进制数据输出缓冲区。
 *  @param[in,out] data_size  入参：缓冲区大小；出参：实际读取的字节数。
 *  @return     返回操作状态。
 *  @retval     0    成功。
 *  @retval     -1   键不存在或缓冲区太小。
 *  @note       N/A。
 *  @see        axk_pal_kv_set_bytes()
 */
int axk_pal_kv_get_bytes(const char *key, void *data, size_t *data_size);

/** @brief 将无符号 8 位整数存入持久化键值存储。
 *
 *  @param[in] key    唯一键名。
 *  @param[in] value  待存储的值。
 *  @return     返回操作状态。
 *  @retval     0    成功。
 *  @retval     -1   失败。
 *  @note       N/A。
 *  @see        axk_pal_kv_get_u8()
 */
int axk_pal_kv_set_u8(const char *key, uint8_t value);

/** @brief 从持久化键值存储读取无符号 8 位整数。
 *
 *  @param[in]  key    待读取的键名。
 *  @param[out] value  读取值输出。
 *  @return     返回操作状态。
 *  @retval     0    成功。
 *  @retval     -1   键不存在。
 *  @note       N/A。
 *  @see        axk_pal_kv_set_u8()
 */
int axk_pal_kv_get_u8(const char *key, uint8_t *value);

/** @brief 将无符号 32 位整数存入持久化键值存储。
 *
 *  @param[in] key    唯一键名。
 *  @param[in] value  待存储的值。
 *  @return     返回操作状态。
 *  @retval     0    成功。
 *  @retval     -1   失败。
 *  @note       N/A。
 *  @see        axk_pal_kv_get_u32()
 */
int axk_pal_kv_set_u32(const char *key, uint32_t value);

/** @brief 从持久化键值存储读取无符号 32 位整数。
 *
 *  @param[in]  key    待读取的键名。
 *  @param[out] value  读取值输出。
 *  @return     返回操作状态。
 *  @retval     0    成功。
 *  @retval     -1   键不存在。
 *  @note       N/A。
 *  @see        axk_pal_kv_set_u32()
 */
int axk_pal_kv_get_u32(const char *key, uint32_t *value);

/** @brief 清空全部持久化键值，用于恢复出厂设置。
 *
 *  @return     返回操作状态。
 *  @retval     0    成功。
 *  @retval     -1   失败。
 *  @note       各芯片实现自己的整块清空方式；清空后重启按默认值运行。
 */
int axk_pal_kv_clear_all(void);

/** @brief 一次性清理历史固件遗留的无用键。
 *
 *  @return     返回操作状态。
 *  @retval     0    成功或无需清理。
 *  @retval     -1   清理失败，下次启动重试。
 *  @note       仅对有遗留键的芯片有实际动作；内部用持久化标志保证只执行一次。
 */
int axk_pal_kv_cleanup_legacy(void);

#ifdef __cplusplus
}
#endif

#endif /* AXK_PAL_STORAGE_H */
