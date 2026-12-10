/**
 * @file      axk_pal_crypto.h
 * @brief     密码学操作平台抽象层。
 * @author    Master-Yang
 * @date      2026-07-21
 * @version   1.0.0
 */

#ifndef AXK_PAL_CRYPTO_H
#define AXK_PAL_CRYPTO_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief AES-256-ECB 加密。
 *
 *  @param[in]  key       32 字节加密密钥。
 *  @param[in]  key_len   密钥长度（必须为 32）。
 *  @param[in]  data_len  数据长度（必须为 16 的倍数）。
 *  @param[in]  data      明文输入缓冲区。
 *  @param[out] out       密文输出缓冲区。
 *  @return     返回操作状态。
 *  @retval     0    成功。
 *  @retval     -1   失败（密钥长度无效或数据未对齐）。
 *  @note       N/A。
 *  @see        axk_pal_aes_ecb_decrypt()
 */
int axk_pal_aes_ecb_encrypt(const uint8_t *key, size_t key_len,
                              size_t data_len, const uint8_t *data, uint8_t *out);

/** @brief AES-256-ECB 解密。
 *
 *  @param[in]  key       32 字节解密密钥。
 *  @param[in]  key_len   密钥长度（必须为 32）。
 *  @param[in]  data_len  数据长度（必须为 16 的倍数）。
 *  @param[in]  data      密文输入缓冲区。
 *  @param[out] out       明文输出缓冲区。
 *  @return     返回操作状态。
 *  @retval     0    成功。
 *  @retval     -1   失败（密钥长度无效或数据未对齐）。
 *  @note       N/A。
 *  @see        axk_pal_aes_ecb_encrypt()
 */
int axk_pal_aes_ecb_decrypt(const uint8_t *key, size_t key_len,
                              size_t data_len, const uint8_t *data, uint8_t *out);

typedef void* axk_pal_sha256_ctx_t;

/** @brief 初始化 SHA-256 哈希上下文。
 *
 *  @param[out] ctx  输出后续操作使用的上下文句柄。
 *  @return     返回操作状态。
 *  @retval     0    成功。
 *  @retval     -1   失败（内存分配错误）。
 *  @note       使用后必须通过 axk_pal_sha256_free() 释放该上下文。
 *  @see        axk_pal_sha256_update(), axk_pal_sha256_finish(), axk_pal_sha256_free()
 */
int axk_pal_sha256_init(axk_pal_sha256_ctx_t *ctx);

/** @brief 向正在进行的 SHA-256 哈希计算喂入数据。
 *
 *  @param[in] ctx   SHA-256 上下文句柄。
 *  @param[in] data  输入数据缓冲区。
 *  @param[in] len   输入数据长度（字节）。
 *  @return     返回操作状态。
 *  @retval     0    成功。
 *  @retval     -1   失败（ctx 为 NULL）。
 *  @note       可在 axk_pal_sha256_finish() 之前多次调用。
 *  @see        axk_pal_sha256_init(), axk_pal_sha256_finish()
 */
int axk_pal_sha256_update(axk_pal_sha256_ctx_t ctx, const uint8_t *data, size_t len);

/** @brief 结束 SHA-256 哈希计算并输出摘要。
 *
 *  @param[in]  ctx  SHA-256 上下文句柄。
 *  @param[out] out  32 字节哈希摘要输出缓冲区。
 *  @return     返回操作状态。
 *  @retval     0    成功。
 *  @retval     -1   失败（ctx 为 NULL）。
 *  @note       调用后上下文即告结束，不能再继续更新。
 *  @see        axk_pal_sha256_init(), axk_pal_sha256_free()
 */
int axk_pal_sha256_finish(axk_pal_sha256_ctx_t ctx, uint8_t out[32]);

/** @brief 释放 SHA-256 上下文并回收所有已分配内存。
 *
 *  @param[in] ctx  SHA-256 上下文句柄。
 *  @return     N/A。
 *  @retval     N/A。
 *  @note       传入 NULL 是安全的（无操作）。
 *  @see        axk_pal_sha256_init()
 */
void axk_pal_sha256_free(axk_pal_sha256_ctx_t ctx);

#ifdef __cplusplus
}
#endif

#endif /* AXK_PAL_CRYPTO_H */
