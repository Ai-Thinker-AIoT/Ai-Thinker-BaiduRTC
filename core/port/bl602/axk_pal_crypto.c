/**
 * @file      axk_pal_crypto.c
 * @brief     BL602 硬件加解密 PAL — AES 与 SHA-256。
 * @author    Master-Yang
 * @date      2026-07-21
 * @version   1.0.0
 */

#include <stdlib.h>
#include <string.h>

#include "bl_sec.h"
#include "utils_sha256.h"

#include "axk_pal/axk_pal_crypto.h"

/* ======================== AES-256-ECB ======================== */

// 使用 BL602 硬件加解密引擎执行 AES-256-ECB 加密。
int axk_pal_aes_ecb_encrypt(const uint8_t *key, size_t key_len,
                              size_t data_len, const uint8_t *data, uint8_t *out)
{
    if (key_len != 32 || data_len == 0 || (data_len % 16) != 0) {
        return -1;
    }

    bl_sec_aes_ecb_encrypt(key, (unsigned int)key_len, data_len, data, out);
    return 0;
}

// 使用 BL602 硬件加解密引擎执行 AES-256-ECB 解密。
int axk_pal_aes_ecb_decrypt(const uint8_t *key, size_t key_len,
                              size_t data_len, const uint8_t *data, uint8_t *out)
{
    if (key_len != 32 || data_len == 0 || (data_len % 16) != 0) {
        return -1;
    }

    bl_sec_aes_ecb_decrypt(key, (unsigned int)key_len, data_len, data, out);
    return 0;
}

/* ======================== SHA-256 ======================== */

// 通过分配并初始化内部状态来初始化 SHA-256 上下文。
int axk_pal_sha256_init(axk_pal_sha256_ctx_t *ctx)
{
    iot_sha256_context *sha_ctx = malloc(sizeof(iot_sha256_context));
    if (sha_ctx == NULL) {
        return -1;
    }

    utils_sha256_init(sha_ctx);
    utils_sha256_starts(sha_ctx);

    *ctx = (axk_pal_sha256_ctx_t)sha_ctx;
    return 0;
}

// 向进行中的 SHA-256 计算喂入数据。
int axk_pal_sha256_update(axk_pal_sha256_ctx_t ctx, const uint8_t *data, size_t len)
{
    if (ctx == NULL) {
        return -1;
    }

    utils_sha256_update((iot_sha256_context *)ctx, data, len);
    return 0;
}

// 结束 SHA-256 计算并生成 32 字节摘要。
int axk_pal_sha256_finish(axk_pal_sha256_ctx_t ctx, uint8_t out[32])
{
    if (ctx == NULL) {
        return -1;
    }

    utils_sha256_finish((iot_sha256_context *)ctx, out);
    return 0;
}

// 释放 SHA-256 上下文及已分配的内存。
void axk_pal_sha256_free(axk_pal_sha256_ctx_t ctx)
{
    if (ctx != NULL) {
        free(ctx);
    }
}
