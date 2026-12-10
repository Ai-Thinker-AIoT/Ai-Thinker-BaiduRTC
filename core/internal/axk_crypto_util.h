/**
 * @file      axk_crypto_util.h
 * @brief     与平台无关的加密工具函数。
 * @author    Master-Yang
 * @date      2026-07-23
 * @version   1.0.0
 *
 * 这些函数基于 PAL 加密原语（axk_pal_sha256_*、axk_pal_aes_ecb_*），
 * 可跨平台完全移植。
 */

#ifndef AXK_CRYPTO_UTIL_H
#define AXK_CRYPTO_UTIL_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 从 6 字节 MAC 地址派生 32 字节 AES 密钥。
 *
 * 使用 SHA-256(MAC || SALT) 生成确定性密钥。
 * 盐值为 "BRTC_SALT_v2"（12 字节，加结尾空字符后其余字节补零，共 16 字节）。
 *
 * @param[in]  mac  6 字节 MAC 地址。
 * @param[out] key  32 字节输出密钥。
 */
void axk_crypto_derive_key(const uint8_t mac[6], uint8_t key[32]);

#ifdef __cplusplus
}
#endif

#endif /* AXK_CRYPTO_UTIL_H */
