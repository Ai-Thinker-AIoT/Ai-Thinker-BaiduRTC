/**
 * @file      blufi_security.h
 * @brief     BLUFI 配网安全接口（DHM 密钥协商 + AES-CFB 加解密）
 * @author    Master-Yang
 * @date      2026-08-28
 * @version   1.0.0
 *
 * 基于 mbedtls（AES/DHM/MD5），随机数经 axk_hal_random。
 */

#ifndef AXK_BLUFI_SECURITY_H
#define AXK_BLUFI_SECURITY_H

#include <stdbool.h>
#include <stdint.h>

/** @brief DHM 密钥协商数据处理。 */
void blufi_dh_negotiate_data_handler(uint8_t *data, int len,
                                     uint8_t **output_data, int *output_len,
                                     bool *need_free);

/** @brief AES-CFB128 加密。 */
int blufi_aes_encrypt(uint8_t iv8, uint8_t *crypt_data, int crypt_len);

/** @brief AES-CFB128 解密。 */
int blufi_aes_decrypt(uint8_t iv8, uint8_t *crypt_data, int crypt_len);

/** @brief CRC16 校验。 */
uint16_t blufi_crc_checksum(uint8_t iv8, uint8_t *data, int len);

/** @brief 初始化安全模块。 */
int blufi_security_init(void);

/** @brief 反初始化安全模块。 */
void blufi_security_deinit(void);

#endif /* AXK_BLUFI_SECURITY_H */
