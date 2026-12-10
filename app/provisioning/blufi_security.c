/**
 * @file      blufi_security.c
 * @brief     BLUFI 配网安全实现
 * @author    xuhongv | 半颗心脏 xuhongv@yeah.net
 * @date      2022-12-16
 * @version   1.0.0
 *
 * DHM 密钥协商 + AES-CFB128 + CRC16，基于 mbedtls；
 * 随机数经 axk_hal_random（平台硬件 RNG）。
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <FreeRTOS.h>
#include <task.h>

#include <mbedtls/aes.h>
#include <mbedtls/dhm.h>
#include <mbedtls/md5.h>

#include "blufi_security.h"
#include "axk_hal_random.h"

/* 协商数据类型（BLUFI 规范） */
#define SEC_TYPE_DH_PARAM_LEN  0x00
#define SEC_TYPE_DH_PARAM_DATA 0x01
#define SEC_TYPE_DH_P          0x02
#define SEC_TYPE_DH_G          0x03
#define SEC_TYPE_DH_PUBLIC     0x04

static const uint16_t crc16_be_table[256] = {
    0x0000, 0x1021, 0x2042, 0x3063, 0x4084, 0x50a5, 0x60c6, 0x70e7, 0x8108, 0x9129, 0xa14a, 0xb16b, 0xc18c, 0xd1ad, 0xe1ce, 0xf1ef,
    0x1231, 0x0210, 0x3273, 0x2252, 0x52b5, 0x4294, 0x72f7, 0x62d6, 0x9339, 0x8318, 0xb37b, 0xa35a, 0xd3bd, 0xc39c, 0xf3ff, 0xe3de,
    0x2462, 0x3443, 0x0420, 0x1401, 0x64e6, 0x74c7, 0x44a4, 0x5485, 0xa56a, 0xb54b, 0x8528, 0x9509, 0xe5ee, 0xf5cf, 0xc5ac, 0xd58d,
    0x3653, 0x2672, 0x1611, 0x0630, 0x76d7, 0x66f6, 0x5695, 0x46b4, 0xb75b, 0xa77a, 0x9719, 0x8738, 0xf7df, 0xe7fe, 0xd79d, 0xc7bc,
    0x48c4, 0x58e5, 0x6886, 0x78a7, 0x0840, 0x1861, 0x2802, 0x3823, 0xc9cc, 0xd9ed, 0xe98e, 0xf9af, 0x8948, 0x9969, 0xa90a, 0xb92b,
    0x5af5, 0x4ad4, 0x7ab7, 0x6a96, 0x1a71, 0x0a50, 0x3a33, 0x2a12, 0xdbfd, 0xcbdc, 0xfbbf, 0xeb9e, 0x9b79, 0x8b58, 0xbb3b, 0xab1a,
    0x6ca6, 0x7c87, 0x4ce4, 0x5cc5, 0x2c22, 0x3c03, 0x0c60, 0x1c41, 0xedae, 0xfd8f, 0xcdec, 0xddcd, 0xad2a, 0xbd0b, 0x8d68, 0x9d49,
    0x7e97, 0x6eb6, 0x5ed5, 0x4ef4, 0x3e13, 0x2e32, 0x1e51, 0x0e70, 0xff9f, 0xefbe, 0xdfdd, 0xcffc, 0xbf1b, 0xaf3a, 0x9f59, 0x8f78,
    0x9188, 0x81a9, 0xb1ca, 0xa1eb, 0xd10c, 0xc12d, 0xf14e, 0xe16f, 0x1080, 0x00a1, 0x30c2, 0x20e3, 0x5004, 0x4025, 0x7046, 0x6067,
    0x83b9, 0x9398, 0xa3fb, 0xb3da, 0xc33d, 0xd31c, 0xe37f, 0xf35e, 0x02b1, 0x1290, 0x22f3, 0x32d2, 0x4235, 0x5214, 0x6277, 0x7256,
    0xb5ea, 0xa5cb, 0x95a8, 0x8589, 0xf56e, 0xe54f, 0xd52c, 0xc50d, 0x34e2, 0x24c3, 0x14a0, 0x0481, 0x7466, 0x6447, 0x5424, 0x4405,
    0xa7db, 0xb7fa, 0x8799, 0x97b8, 0xe75f, 0xf77e, 0xc71d, 0xd73c, 0x26d3, 0x36f2, 0x0691, 0x16b0, 0x6657, 0x7676, 0x4615, 0x5634,
    0xd94c, 0xc96d, 0xf90e, 0xe92f, 0x99c8, 0x89e9, 0xb98a, 0xa9ab, 0x5844, 0x4865, 0x7806, 0x6827, 0x18c0, 0x08e1, 0x3882, 0x28a3,
    0xcb7d, 0xdb5c, 0xeb3f, 0xfb1e, 0x8bf9, 0x9bd8, 0xabbb, 0xbb9a, 0x4a75, 0x5a54, 0x6a37, 0x7a16, 0x0af1, 0x1ad0, 0x2ab3, 0x3a92,
    0xfd2e, 0xed0f, 0xdd6c, 0xcd4d, 0xbdaa, 0xad8b, 0x9de8, 0x8dc9, 0x7c26, 0x6c07, 0x5c64, 0x4c45, 0x3ca2, 0x2c83, 0x1ce0, 0x0cc1,
    0xef1f, 0xff3e, 0xcf5d, 0xdf7c, 0xaf9b, 0xbfba, 0x8fd9, 0x9ff8, 0x6e17, 0x7e36, 0x4e55, 0x5e74, 0x2e93, 0x3eb2, 0x0ed1, 0x1ef0 };

struct blufi_security {
#define DH_SELF_PUB_KEY_LEN 128
#define DH_SELF_PUB_KEY_BIT_LEN (DH_SELF_PUB_KEY_LEN * 8)
    uint8_t self_public_key[DH_SELF_PUB_KEY_LEN];
#define SHARE_KEY_LEN 128
#define SHARE_KEY_BIT_LEN (SHARE_KEY_LEN * 8)
    uint8_t share_key[SHARE_KEY_LEN];
    size_t share_len;
#define PSK_LEN 16
    uint8_t psk[PSK_LEN];
    uint8_t *dh_param;
    int dh_param_len;
    int dhm_len;    /* 协商出的模长（字节）：兼容 mbedTLS v2/v3 的取值方式 */
    uint8_t iv[16];
    mbedtls_dhm_context dhm;
    mbedtls_aes_context aes;
};

#define MIN_UM(a, b) (((a) < (b)) ? (a) : (b))

static struct blufi_security *blufi_sec;

/**
 * @brief CRC16 高位优先计算。
 */
static uint16_t axk_rom_crc16_be(uint16_t crc, uint8_t const *buf, uint32_t len)
{
    unsigned int i;

    crc = ~crc;
    for (i = 0; i < len; i++) {
        crc = crc16_be_table[(crc >> 8) ^ buf[i]] ^ (crc << 8);
    }
    return ~crc;
}

/**
 * @brief 填充随机字节（平台硬件 RNG）。
 */
void axk_fill_random(void *buf, size_t len)
{
    if (buf == NULL || len == 0) {
        return;
    }
    axk_hal_random_fill((uint8_t *)buf, len);
}

/**
 * @brief mbedtls 随机回调。
 */
static int myrand(void *rng_state, unsigned char *output, size_t len)
{
    (void)rng_state;
    axk_fill_random(output, len);
    return 0;
}

/**
 * @brief 设置 AES 加密密钥（独立任务执行）。
 */
static void TaskAES(void *p)
{
    (void)p;
    mbedtls_aes_setkey_enc(&blufi_sec->aes, blufi_sec->psk, 128);
    vTaskDelete(NULL);
}

/**
 * @brief DHM 密钥协商数据处理。
 */
void blufi_dh_negotiate_data_handler(uint8_t *data, int len,
                                     uint8_t **output_data, int *output_len,
                                     bool *need_free)
{
    int ret;
    uint8_t type;

    if (data == NULL || len <= 0) {
        return;
    }
    type = data[0];
    if (blufi_sec == NULL) {
        printf("[BLUFI-SEC] security not initialized\r\n");
        return;
    }

    switch (type) {
    case SEC_TYPE_DH_PARAM_LEN:
        blufi_sec->dh_param_len = ((data[1] << 8) | data[2]);
        if (blufi_sec->dh_param != NULL) {
            free(blufi_sec->dh_param);
            blufi_sec->dh_param = NULL;
        }
        blufi_sec->dh_param = (uint8_t *)malloc((size_t)blufi_sec->dh_param_len);
        if (blufi_sec->dh_param == NULL) {
            printf("[BLUFI-SEC] dh param malloc failed\r\n");
            return;
        }
        break;

    case SEC_TYPE_DH_PARAM_DATA: {
        uint8_t *param;

        if (blufi_sec->dh_param == NULL) {
            printf("[BLUFI-SEC] dh_param NULL\r\n");
            return;
        }
        param = blufi_sec->dh_param;
        memcpy(blufi_sec->dh_param, &data[1], (size_t)blufi_sec->dh_param_len);
        ret = mbedtls_dhm_read_params(&blufi_sec->dhm, &param,
                                      &param[blufi_sec->dh_param_len]);
        if (ret != 0) {
            printf("[BLUFI-SEC] read params failed %d\r\n", ret);
            return;
        }
        free(blufi_sec->dh_param);
        blufi_sec->dh_param = NULL;

#if defined(MBEDTLS_VERSION_NUMBER) && (MBEDTLS_VERSION_NUMBER >= 0x03000000)
        /* mbedTLS v3：DHM 上下文不透明，取模长用访问器 */
        blufi_sec->dhm_len = (int)mbedtls_dhm_get_len(&blufi_sec->dhm);
#else
        blufi_sec->dhm_len = (int)mbedtls_mpi_size(&blufi_sec->dhm.P);
#endif
        ret = mbedtls_dhm_make_public(&blufi_sec->dhm,
                                      blufi_sec->dhm_len,
                                      blufi_sec->self_public_key,
                                      blufi_sec->dhm_len,
                                      myrand, NULL);
        if (ret != 0) {
            printf("[BLUFI-SEC] make public failed %d\r\n", ret);
            return;
        }

        mbedtls_dhm_calc_secret(&blufi_sec->dhm,
                                blufi_sec->share_key,
                                SHARE_KEY_BIT_LEN,
                                &blufi_sec->share_len,
                                NULL, NULL);
        mbedtls_md5(blufi_sec->share_key, blufi_sec->share_len,
                    blufi_sec->psk);

        xTaskCreate(TaskAES, (char *)"TaskAES", 1024 * 2, NULL, 13, NULL);
        vTaskDelay(1000 / portTICK_RATE_MS);

        *output_data = &blufi_sec->self_public_key[0];
        *output_len = blufi_sec->dhm_len;
        *need_free = false;
        break;
    }
    case SEC_TYPE_DH_P:
    case SEC_TYPE_DH_G:
    case SEC_TYPE_DH_PUBLIC:
        break;
    }
}

/**
 * @brief AES-CFB128 加密。
 */
int blufi_aes_encrypt(uint8_t iv8, uint8_t *crypt_data, int crypt_len)
{
    int ret;
    size_t iv_offset = 0;
    uint8_t iv0[16];

    if (blufi_sec == NULL || crypt_data == NULL || crypt_len <= 0) {
        return -1;
    }
    memcpy(iv0, blufi_sec->iv, sizeof(blufi_sec->iv));
    iv0[0] = iv8;
    ret = mbedtls_aes_crypt_cfb128(&blufi_sec->aes, MBEDTLS_AES_ENCRYPT,
                                   (size_t)crypt_len, &iv_offset, iv0,
                                   crypt_data, crypt_data);
    return (ret == 0) ? crypt_len : -1;
}

/**
 * @brief AES-CFB128 解密。
 */
int blufi_aes_decrypt(uint8_t iv8, uint8_t *crypt_data, int crypt_len)
{
    int ret;
    size_t iv_offset = 0;
    uint8_t iv0[16];

    if (blufi_sec == NULL || crypt_data == NULL || crypt_len <= 0) {
        return -1;
    }
    memcpy(iv0, blufi_sec->iv, sizeof(blufi_sec->iv));
    iv0[0] = iv8;
    ret = mbedtls_aes_crypt_cfb128(&blufi_sec->aes, MBEDTLS_AES_DECRYPT,
                                   (size_t)crypt_len, &iv_offset, iv0,
                                   crypt_data, crypt_data);
    return (ret == 0) ? crypt_len : -1;
}

/**
 * @brief CRC16 校验。
 */
uint16_t blufi_crc_checksum(uint8_t iv8, uint8_t *data, int len)
{
    (void)iv8;
    return axk_rom_crc16_be(0, data, (uint32_t)len);
}

/**
 * @brief 初始化安全模块。
 */
int blufi_security_init(void)
{
    blufi_sec = (struct blufi_security *)malloc(sizeof(struct blufi_security));
    if (blufi_sec == NULL) {
        return 1;
    }
    memset(blufi_sec, 0, sizeof(struct blufi_security));
    mbedtls_dhm_init(&blufi_sec->dhm);
    mbedtls_aes_init(&blufi_sec->aes);
    return 0;
}

/**
 * @brief 反初始化安全模块。
 */
void blufi_security_deinit(void)
{
    if (blufi_sec == NULL) {
        return;
    }
    if (blufi_sec->dh_param != NULL) {
        free(blufi_sec->dh_param);
        blufi_sec->dh_param = NULL;
    }
    mbedtls_dhm_free(&blufi_sec->dhm);
    mbedtls_aes_free(&blufi_sec->aes);
    memset(blufi_sec, 0, sizeof(struct blufi_security));
    free(blufi_sec);
    blufi_sec = NULL;
}
