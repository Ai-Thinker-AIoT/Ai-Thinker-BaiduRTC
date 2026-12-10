/**
 * @file      axk_rtc_crypto.h
 * @brief     RTC 应用加密接口
 * @author    Master-Yang
 * @date      2026-08-27
 * @version   1.0.0
 *
 * AES-256-ECB 加解密与密钥派生；底层经 core PAL 加密接口。
 * 算法与盐值取值固定，改动会使设备已存储的密文无法解出。
 */

#ifndef AXK_RTC_CRYPTO_H
#define AXK_RTC_CRYPTO_H

#include <stddef.h>
#include <stdint.h>

/** @brief AES-256 ECB 加密：明文 → 密文。
 *
 *  @param[in]  data  明文数据指针。
 *  @param[in]  len   明文数据长度（字节），需为 16 字节整数倍。
 *  @param[out] out   密文输出缓冲，长度需 ≥ len。
 *  @param[in]  key   32 字节 AES-256 密钥。
 *  @note       明文长度非 16 整数倍时由调用方补零对齐。
 */
void axk_crypto_encrypt(const uint8_t *data, size_t len, uint8_t *out,
                        const uint8_t *key);

/** @brief AES-256 ECB 解密：密文 → 明文。 */
void axk_crypto_decrypt(const uint8_t *data, size_t len, uint8_t *out,
                        const uint8_t *key);

/** @brief 从 MAC 地址派生 AES-256 密钥：SHA-256(MAC + 固定盐)。 */
void axk_crypto_derive_key_impl(const uint8_t mac[6], uint8_t key[32]);

/** @brief 计算连接参数查询密文（AES-256-ECB, PKCS#7 填充, 大写十六进制输出）。 */
int axk_crypto_aes_ecb_encrypt_hex(const char *plain,
                                   char *out_hex, size_t out_hex_size);

#endif /* AXK_RTC_CRYPTO_H */
