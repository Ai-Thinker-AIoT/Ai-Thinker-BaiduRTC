/**
 * @file      axk_pal_crypto.c
 * @brief     BL616CL 加解密 PAL — AES-256-ECB（软件）与 SHA-256（硬件）。
 * @author    Master-Yang
 * @date      2026-09-16
 * @version   1.1.0
 *
 * AES 用软件实现：安全引擎与 Wi-Fi 协议栈共用，联网后调用会返回成功但结果
 * 无效（同一份密文开机可解、联网后解出乱码，重试与重新初始化无效）。
 * 参数加解密的数据量只有数十字节，软件实现开销可忽略，且不依赖外设状态。
 *
 * SHA-256 仍走安全引擎：密钥在开机阶段派生一次后缓存，不再重复调用；引擎
 * 按总线地址直接读写参与运算的数据缓冲，缓冲必须位于不使能缓存的 RAM 段
 * （`.nocache_noinit_ram`）并按 32 字节对齐，否则结果对 CPU 不可见。
 */

#include <stdbool.h>
#include <string.h>

#include "FreeRTOS.h"
#include "semphr.h"

#include "bflb_sec_sha.h"
#include "compiler/compiler_ld.h"

#include "axk_pal/axk_pal_crypto.h"

/* 非缓存数据缓冲：容量覆盖单次业务数据（凭证与配置 JSON） */
#define AXK_SEC_BUF_SIZE 256

/* SHA-256 上下文池：静态分配，避免堆内存落在使能缓存的段 */
#define AXK_SHA_CTX_POOL 4

static ATTR_NOCACHE_NOINIT_RAM_SECTION uint8_t s_sha_in[AXK_SEC_BUF_SIZE] __attribute__((aligned(32)));
static ATTR_NOCACHE_NOINIT_RAM_SECTION struct bflb_sha256_ctx_s s_sha_ctx[AXK_SHA_CTX_POOL] __attribute__((aligned(32)));

/* 安全引擎设备句柄（首次使用时惰性获取） */
static struct bflb_device_s *s_sha_dev;

/* 非缓存缓冲互斥：同一时刻只允许一个调用方使用共享缓冲 */
static SemaphoreHandle_t s_sec_mutex;
static uint8_t s_sha_ctx_next;

// 获取非缓存缓冲使用权。
static bool axk_sec_buf_acquire(void)
{
    if (s_sec_mutex == NULL) {
        s_sec_mutex = xSemaphoreCreateMutex();
        if (s_sec_mutex == NULL) {
            return false;
        }
    }
    return xSemaphoreTake(s_sec_mutex, portMAX_DELAY) == pdTRUE;
}

// 释放非缓存缓冲使用权。
static void axk_sec_buf_release(void)
{
    if (s_sec_mutex != NULL) {
        xSemaphoreGive(s_sec_mutex);
    }
}

// 获取 SHA 安全引擎设备句柄，首次获取时申请访问权限。
static struct bflb_device_s *axk_sha_dev(void)
{
    if (s_sha_dev == NULL) {
        s_sha_dev = bflb_device_get_by_name(BFLB_NAME_SEC_SHA);
        if (s_sha_dev != NULL) {
            bflb_group0_request_sha_access(s_sha_dev);
        }
    }
    return s_sha_dev;
}

/* ======================== AES-256-ECB（软件） ======================== */

#define AXK_AES_BLOCK_SIZE  16
#define AXK_AES256_ROUNDS   14
#define AXK_AES256_RK_SIZE  (AXK_AES_BLOCK_SIZE * (AXK_AES256_ROUNDS + 1))

static const uint8_t s_aes_sbox[256] = {
    0x63, 0x7c, 0x77, 0x7b, 0xf2, 0x6b, 0x6f, 0xc5, 0x30, 0x01, 0x67, 0x2b, 0xfe, 0xd7, 0xab, 0x76,
    0xca, 0x82, 0xc9, 0x7d, 0xfa, 0x59, 0x47, 0xf0, 0xad, 0xd4, 0xa2, 0xaf, 0x9c, 0xa4, 0x72, 0xc0,
    0xb7, 0xfd, 0x93, 0x26, 0x36, 0x3f, 0xf7, 0xcc, 0x34, 0xa5, 0xe5, 0xf1, 0x71, 0xd8, 0x31, 0x15,
    0x04, 0xc7, 0x23, 0xc3, 0x18, 0x96, 0x05, 0x9a, 0x07, 0x12, 0x80, 0xe2, 0xeb, 0x27, 0xb2, 0x75,
    0x09, 0x83, 0x2c, 0x1a, 0x1b, 0x6e, 0x5a, 0xa0, 0x52, 0x3b, 0xd6, 0xb3, 0x29, 0xe3, 0x2f, 0x84,
    0x53, 0xd1, 0x00, 0xed, 0x20, 0xfc, 0xb1, 0x5b, 0x6a, 0xcb, 0xbe, 0x39, 0x4a, 0x4c, 0x58, 0xcf,
    0xd0, 0xef, 0xaa, 0xfb, 0x43, 0x4d, 0x33, 0x85, 0x45, 0xf9, 0x02, 0x7f, 0x50, 0x3c, 0x9f, 0xa8,
    0x51, 0xa3, 0x40, 0x8f, 0x92, 0x9d, 0x38, 0xf5, 0xbc, 0xb6, 0xda, 0x21, 0x10, 0xff, 0xf3, 0xd2,
    0xcd, 0x0c, 0x13, 0xec, 0x5f, 0x97, 0x44, 0x17, 0xc4, 0xa7, 0x7e, 0x3d, 0x64, 0x5d, 0x19, 0x73,
    0x60, 0x81, 0x4f, 0xdc, 0x22, 0x2a, 0x90, 0x88, 0x46, 0xee, 0xb8, 0x14, 0xde, 0x5e, 0x0b, 0xdb,
    0xe0, 0x32, 0x3a, 0x0a, 0x49, 0x06, 0x24, 0x5c, 0xc2, 0xd3, 0xac, 0x62, 0x91, 0x95, 0xe4, 0x79,
    0xe7, 0xc8, 0x37, 0x6d, 0x8d, 0xd5, 0x4e, 0xa9, 0x6c, 0x56, 0xf4, 0xea, 0x65, 0x7a, 0xae, 0x08,
    0xba, 0x78, 0x25, 0x2e, 0x1c, 0xa6, 0xb4, 0xc6, 0xe8, 0xdd, 0x74, 0x1f, 0x4b, 0xbd, 0x8b, 0x8a,
    0x70, 0x3e, 0xb5, 0x66, 0x48, 0x03, 0xf6, 0x0e, 0x61, 0x35, 0x57, 0xb9, 0x86, 0xc1, 0x1d, 0x9e,
    0xe1, 0xf8, 0x98, 0x11, 0x69, 0xd9, 0x8e, 0x94, 0x9b, 0x1e, 0x87, 0xe9, 0xce, 0x55, 0x28, 0xdf,
    0x8c, 0xa1, 0x89, 0x0d, 0xbf, 0xe6, 0x42, 0x68, 0x41, 0x99, 0x2d, 0x0f, 0xb0, 0x54, 0xbb, 0x16,
};

static const uint8_t s_aes_rsbox[256] = {
    0x52, 0x09, 0x6a, 0xd5, 0x30, 0x36, 0xa5, 0x38, 0xbf, 0x40, 0xa3, 0x9e, 0x81, 0xf3, 0xd7, 0xfb,
    0x7c, 0xe3, 0x39, 0x82, 0x9b, 0x2f, 0xff, 0x87, 0x34, 0x8e, 0x43, 0x44, 0xc4, 0xde, 0xe9, 0xcb,
    0x54, 0x7b, 0x94, 0x32, 0xa6, 0xc2, 0x23, 0x3d, 0xee, 0x4c, 0x95, 0x0b, 0x42, 0xfa, 0xc3, 0x4e,
    0x08, 0x2e, 0xa1, 0x66, 0x28, 0xd9, 0x24, 0xb2, 0x76, 0x5b, 0xa2, 0x49, 0x6d, 0x8b, 0xd1, 0x25,
    0x72, 0xf8, 0xf6, 0x64, 0x86, 0x68, 0x98, 0x16, 0xd4, 0xa4, 0x5c, 0xcc, 0x5d, 0x65, 0xb6, 0x92,
    0x6c, 0x70, 0x48, 0x50, 0xfd, 0xed, 0xb9, 0xda, 0x5e, 0x15, 0x46, 0x57, 0xa7, 0x8d, 0x9d, 0x84,
    0x90, 0xd8, 0xab, 0x00, 0x8c, 0xbc, 0xd3, 0x0a, 0xf7, 0xe4, 0x58, 0x05, 0xb8, 0xb3, 0x45, 0x06,
    0xd0, 0x2c, 0x1e, 0x8f, 0xca, 0x3f, 0x0f, 0x02, 0xc1, 0xaf, 0xbd, 0x03, 0x01, 0x13, 0x8a, 0x6b,
    0x3a, 0x91, 0x11, 0x41, 0x4f, 0x67, 0xdc, 0xea, 0x97, 0xf2, 0xcf, 0xce, 0xf0, 0xb4, 0xe6, 0x73,
    0x96, 0xac, 0x74, 0x22, 0xe7, 0xad, 0x35, 0x85, 0xe2, 0xf9, 0x37, 0xe8, 0x1c, 0x75, 0xdf, 0x6e,
    0x47, 0xf1, 0x1a, 0x71, 0x1d, 0x29, 0xc5, 0x89, 0x6f, 0xb7, 0x62, 0x0e, 0xaa, 0x18, 0xbe, 0x1b,
    0xfc, 0x56, 0x3e, 0x4b, 0xc6, 0xd2, 0x79, 0x20, 0x9a, 0xdb, 0xc0, 0xfe, 0x78, 0xcd, 0x5a, 0xf4,
    0x1f, 0xdd, 0xa8, 0x33, 0x88, 0x07, 0xc7, 0x31, 0xb1, 0x12, 0x10, 0x59, 0x27, 0x80, 0xec, 0x5f,
    0x60, 0x51, 0x7f, 0xa9, 0x19, 0xb5, 0x4a, 0x0d, 0x2d, 0xe5, 0x7a, 0x9f, 0x93, 0xc9, 0x9c, 0xef,
    0xa0, 0xe0, 0x3b, 0x4d, 0xae, 0x2a, 0xf5, 0xb0, 0xc8, 0xeb, 0xbb, 0x3c, 0x83, 0x53, 0x99, 0x61,
    0x17, 0x2b, 0x04, 0x7e, 0xba, 0x77, 0xd6, 0x26, 0xe1, 0x69, 0x14, 0x63, 0x55, 0x21, 0x0c, 0x7d,
};

/* 轮密钥：调用方通过 s_sec_mutex 串行化，避免每次在栈上展开 240 字节 */
static uint8_t s_aes_rk[AXK_AES256_RK_SIZE];

// GF(2^8) 上的 x 乘 2。
static uint8_t axk_aes_xtime(uint8_t x)
{
    return (uint8_t)((x << 1) ^ (((x >> 7) & 0x01) * 0x1b));
}

// GF(2^8) 乘法。
static uint8_t axk_aes_mul(uint8_t a, uint8_t b)
{
    uint8_t p = 0;
    int i;

    for (i = 0; i < 8; i++) {
        if ((b & 0x01) != 0) {
            p ^= a;
        }
        a = axk_aes_xtime(a);
        b >>= 1;
    }
    return p;
}

// AES-256 密钥扩展，输出 15 组轮密钥。
static void axk_aes256_expand_key(const uint8_t *key, uint8_t *rk)
{
    uint8_t rcon = 0x01;
    size_t i;

    memcpy(rk, key, 32);
    for (i = 32; i < AXK_AES256_RK_SIZE; i += 4) {
        uint8_t t[4];

        memcpy(t, &rk[i - 4], 4);
        if ((i % 32) == 0) {
            uint8_t tmp = t[0];

            t[0] = (uint8_t)(s_aes_sbox[t[1]] ^ rcon);
            t[1] = s_aes_sbox[t[2]];
            t[2] = s_aes_sbox[t[3]];
            t[3] = s_aes_sbox[tmp];
            rcon = axk_aes_xtime(rcon);
        } else if ((i % 32) == 16) {
            t[0] = s_aes_sbox[t[0]];
            t[1] = s_aes_sbox[t[1]];
            t[2] = s_aes_sbox[t[2]];
            t[3] = s_aes_sbox[t[3]];
        }
        rk[i + 0] = (uint8_t)(rk[i - 32 + 0] ^ t[0]);
        rk[i + 1] = (uint8_t)(rk[i - 32 + 1] ^ t[1]);
        rk[i + 2] = (uint8_t)(rk[i - 32 + 2] ^ t[2]);
        rk[i + 3] = (uint8_t)(rk[i - 32 + 3] ^ t[3]);
    }
}

// 轮密钥加。
static void axk_aes_add_round_key(uint8_t *s, const uint8_t *rk)
{
    int i;

    for (i = 0; i < AXK_AES_BLOCK_SIZE; i++) {
        s[i] ^= rk[i];
    }
}

// SubBytes + ShiftRows。
static void axk_aes_sub_shift(uint8_t *s)
{
    uint8_t t[AXK_AES_BLOCK_SIZE];
    int i;

    for (i = 0; i < AXK_AES_BLOCK_SIZE; i++) {
        t[i] = s_aes_sbox[s[i]];
    }
    s[0] = t[0];  s[1] = t[5];  s[2] = t[10]; s[3] = t[15];
    s[4] = t[4];  s[5] = t[9];  s[6] = t[14]; s[7] = t[3];
    s[8] = t[8];  s[9] = t[13]; s[10] = t[2]; s[11] = t[7];
    s[12] = t[12]; s[13] = t[1]; s[14] = t[6]; s[15] = t[11];
}

// InvShiftRows + InvSubBytes。
static void axk_aes_inv_sub_shift(uint8_t *s)
{
    uint8_t t[AXK_AES_BLOCK_SIZE];
    int i;

    t[0] = s[0];  t[1] = s[13]; t[2] = s[10]; t[3] = s[7];
    t[4] = s[4];  t[5] = s[1];  t[6] = s[14]; t[7] = s[11];
    t[8] = s[8];  t[9] = s[5];  t[10] = s[2]; t[11] = s[15];
    t[12] = s[12]; t[13] = s[9]; t[14] = s[6]; t[15] = s[3];
    for (i = 0; i < AXK_AES_BLOCK_SIZE; i++) {
        s[i] = s_aes_rsbox[t[i]];
    }
}

// MixColumns。
static void axk_aes_mix_columns(uint8_t *s)
{
    int c;

    for (c = 0; c < 4; c++) {
        uint8_t *col = &s[c * 4];
        uint8_t a0 = col[0], a1 = col[1], a2 = col[2], a3 = col[3];

        col[0] = (uint8_t)(axk_aes_mul(a0, 2) ^ axk_aes_mul(a1, 3) ^ a2 ^ a3);
        col[1] = (uint8_t)(a0 ^ axk_aes_mul(a1, 2) ^ axk_aes_mul(a2, 3) ^ a3);
        col[2] = (uint8_t)(a0 ^ a1 ^ axk_aes_mul(a2, 2) ^ axk_aes_mul(a3, 3));
        col[3] = (uint8_t)(axk_aes_mul(a0, 3) ^ a1 ^ a2 ^ axk_aes_mul(a3, 2));
    }
}

// InvMixColumns。
static void axk_aes_inv_mix_columns(uint8_t *s)
{
    int c;

    for (c = 0; c < 4; c++) {
        uint8_t *col = &s[c * 4];
        uint8_t a0 = col[0], a1 = col[1], a2 = col[2], a3 = col[3];

        col[0] = (uint8_t)(axk_aes_mul(a0, 14) ^ axk_aes_mul(a1, 11) ^
                           axk_aes_mul(a2, 13) ^ axk_aes_mul(a3, 9));
        col[1] = (uint8_t)(axk_aes_mul(a0, 9) ^ axk_aes_mul(a1, 14) ^
                           axk_aes_mul(a2, 11) ^ axk_aes_mul(a3, 13));
        col[2] = (uint8_t)(axk_aes_mul(a0, 13) ^ axk_aes_mul(a1, 9) ^
                           axk_aes_mul(a2, 14) ^ axk_aes_mul(a3, 11));
        col[3] = (uint8_t)(axk_aes_mul(a0, 11) ^ axk_aes_mul(a1, 13) ^
                           axk_aes_mul(a2, 9) ^ axk_aes_mul(a3, 14));
    }
}

// 单块加密。
static void axk_aes256_encrypt_block(const uint8_t *rk, const uint8_t *in, uint8_t *out)
{
    uint8_t s[AXK_AES_BLOCK_SIZE];
    int round;

    memcpy(s, in, AXK_AES_BLOCK_SIZE);
    axk_aes_add_round_key(s, rk);
    for (round = 1; round < AXK_AES256_ROUNDS; round++) {
        axk_aes_sub_shift(s);
        axk_aes_mix_columns(s);
        axk_aes_add_round_key(s, &rk[round * AXK_AES_BLOCK_SIZE]);
    }
    axk_aes_sub_shift(s);
    axk_aes_add_round_key(s, &rk[AXK_AES256_ROUNDS * AXK_AES_BLOCK_SIZE]);
    memcpy(out, s, AXK_AES_BLOCK_SIZE);
}

// 单块解密。
static void axk_aes256_decrypt_block(const uint8_t *rk, const uint8_t *in, uint8_t *out)
{
    uint8_t s[AXK_AES_BLOCK_SIZE];
    int round;

    memcpy(s, in, AXK_AES_BLOCK_SIZE);
    axk_aes_add_round_key(s, &rk[AXK_AES256_ROUNDS * AXK_AES_BLOCK_SIZE]);
    for (round = AXK_AES256_ROUNDS - 1; round >= 1; round--) {
        axk_aes_inv_sub_shift(s);
        axk_aes_add_round_key(s, &rk[round * AXK_AES_BLOCK_SIZE]);
        axk_aes_inv_mix_columns(s);
    }
    axk_aes_inv_sub_shift(s);
    axk_aes_add_round_key(s, rk);
    memcpy(out, s, AXK_AES_BLOCK_SIZE);
}

// 软件 AES-256-ECB 多块运算。
static int axk_aes_ecb_op(const uint8_t *key, size_t key_len, size_t data_len,
                          const uint8_t *data, uint8_t *out, bool encrypt)
{
    size_t off;

    if (key == NULL || data == NULL || out == NULL) {
        return -1;
    }
    if (key_len != 32 || data_len == 0 || (data_len % AXK_AES_BLOCK_SIZE) != 0) {
        return -1;
    }
    if (!axk_sec_buf_acquire()) {
        return -1;
    }

    axk_aes256_expand_key(key, s_aes_rk);
    for (off = 0; off < data_len; off += AXK_AES_BLOCK_SIZE) {
        if (encrypt) {
            axk_aes256_encrypt_block(s_aes_rk, &data[off], &out[off]);
        } else {
            axk_aes256_decrypt_block(s_aes_rk, &data[off], &out[off]);
        }
    }
    memset(s_aes_rk, 0, sizeof(s_aes_rk));

    axk_sec_buf_release();
    return 0;
}

// 使用软件实现执行 AES-256-ECB 加密。
int axk_pal_aes_ecb_encrypt(const uint8_t *key, size_t key_len,
                              size_t data_len, const uint8_t *data, uint8_t *out)
{
    return axk_aes_ecb_op(key, key_len, data_len, data, out, true);
}

// 使用软件实现执行 AES-256-ECB 解密。
int axk_pal_aes_ecb_decrypt(const uint8_t *key, size_t key_len,
                              size_t data_len, const uint8_t *data, uint8_t *out)
{
    return axk_aes_ecb_op(key, key_len, data_len, data, out, false);
}

/* ======================== SHA-256 ======================== */

// 初始化 SHA-256 上下文：从静态池取一个非缓存上下文。
int axk_pal_sha256_init(axk_pal_sha256_ctx_t *ctx)
{
    struct bflb_device_s *sha;
    struct bflb_sha256_ctx_s *sha_ctx;

    if (ctx == NULL) {
        return -1;
    }

    sha = axk_sha_dev();
    if (sha == NULL) {
        return -1;
    }

    if (!axk_sec_buf_acquire()) {
        return -1;
    }
    sha_ctx = &s_sha_ctx[s_sha_ctx_next++ % AXK_SHA_CTX_POOL];
    memset(sha_ctx, 0, sizeof(*sha_ctx));
    bflb_sha_init(sha, SHA_MODE_SHA256);
    bflb_sha256_start(sha, sha_ctx);
    axk_sec_buf_release();

    *ctx = (axk_pal_sha256_ctx_t)sha_ctx;
    return 0;
}

// 向进行中的 SHA-256 计算喂入数据：分块经非缓存缓冲转发。
int axk_pal_sha256_update(axk_pal_sha256_ctx_t ctx, const uint8_t *data, size_t len)
{
    struct bflb_device_s *sha;

    if (ctx == NULL || (data == NULL && len != 0)) {
        return -1;
    }

    sha = axk_sha_dev();
    if (sha == NULL) {
        return -1;
    }

    while (len > 0) {
        size_t chunk = (len > sizeof(s_sha_in)) ? sizeof(s_sha_in) : len;

        if (!axk_sec_buf_acquire()) {
            return -1;
        }
        memcpy(s_sha_in, data, chunk);
        if (bflb_sha256_update(sha, (struct bflb_sha256_ctx_s *)ctx, s_sha_in,
                               (uint32_t)chunk) != 0) {
            axk_sec_buf_release();
            return -1;
        }
        memset(s_sha_in, 0, chunk);
        axk_sec_buf_release();

        data += chunk;
        len -= chunk;
    }
    return 0;
}

// 结束 SHA-256 计算并生成 32 字节摘要（摘要由引擎寄存器读出）。
int axk_pal_sha256_finish(axk_pal_sha256_ctx_t ctx, uint8_t out[32])
{
    struct bflb_device_s *sha;

    if (ctx == NULL || out == NULL) {
        return -1;
    }

    sha = axk_sha_dev();
    if (sha == NULL) {
        return -1;
    }
    bflb_sha256_finish(sha, (struct bflb_sha256_ctx_s *)ctx, out);
    return 0;
}

// 释放 SHA-256 上下文：上下文来自静态池，无需释放。
void axk_pal_sha256_free(axk_pal_sha256_ctx_t ctx)
{
    (void)ctx;
}
