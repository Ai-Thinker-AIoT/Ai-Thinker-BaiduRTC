/**
 * @file    axk_crypto_util.c
 * @brief   平台无关的加密工具实现。
 * @author  Master-Yang
 * @date    2026-07-23
 * @version 1.0.0
 */

#include <string.h>

#include "axk_pal/axk_pal_crypto.h"

#include "axk_crypto_util.h"

/* 密钥派生盐值（16 字节，字符串不足部分补零） */
static const uint8_t s_axk_salt[16] = "BRTC_SALT_v2";

// 通过 SHA-256 从 MAC 地址派生 AES-256 密钥。
void axk_crypto_derive_key(const uint8_t mac[6], uint8_t key[32])
{
    uint8_t input[22];  /* 6（MAC）+ 16（盐值） */

    memcpy(input, mac, 6);
    memcpy(input + 6, s_axk_salt, 16);

    axk_pal_sha256_ctx_t ctx;
    if (axk_pal_sha256_init(&ctx) == 0) {
        axk_pal_sha256_update(ctx, input, sizeof(input));
        axk_pal_sha256_finish(ctx, key);
        axk_pal_sha256_free(ctx);
    }

    memset(input, 0, sizeof(input));
}
