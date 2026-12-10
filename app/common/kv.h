/**
 * @file      kv.h
 * @brief     EasyFlash 键值存储封装接口
 * @author    Master-Yang
 * @date      2026-08-27
 * @version   1.0.0
 *
 * 类型化键值读写封装 + 预编译库 ABI 符号（ef_*）。
 * 所有 KV key 常量集中于此。
 */

#ifndef AXK_KV_H
#define AXK_KV_H

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

/* 读取空值返回码 */
#define EF_READ_EMPTY 0

/* WiFi 配网参数 */
#define ssid_key         "wifi_ssid"
#define pwd_key          "wifi_password"

/* 系统配置参数 */
#define volume_key       "radio_volume"
#define SERVER_HOST      "server_host"
#define SERVER_PORT      "server_port"
#define _printf_key      "printf_enble"
#define uart_baudrate_key "g_axk_uart_baudrate"
#define config_led_key   "g_axk_config_led"
#define ai_volume_key    "ai_volume"

/* 产测状态：主机重启时据此把仍停留在测试模式的语音器件拉出产测 */
#define factory_active_key "factory_active"

/* 方式二加密参数 key (AK/SK) */
#define EF_KEY_BRTC_APPID_C   "btc_appid_c"
#define EF_KEY_BRTC_LICENSE_C "btc_lic_c"
#define EF_KEY_BRTC_AK_C      "btc_ak_c"
#define EF_KEY_BRTC_SK_C      "btc_sk_c"

/* 方式一参数 key (instance_id + token) */
#define EF_KEY_BRTC_INST_ID   "brtc_instid"
#define EF_KEY_BRTC_TOKEN     "brtc_token"
#define EF_KEY_BRTC_LIC_OK    "brtc_lic_ok"

/* 字节数组 */
bool axk_ef_set_bytes(const char *key, uint8_t *value, int len);
int axk_ef_get_bytes(const char *key, uint8_t *value, int len);
bool axk_ef_del_key(const char *key);

/* 标量类型 */
bool axk_ef_set_u16(const char *key, uint16_t value);
bool axk_ef_get_u16(const char *key, uint16_t *value);
bool axk_ef_set_u32(const char *key, uint32_t value);
bool axk_ef_get_u32(const char *key, uint32_t *value);
bool axk_ef_set_int(const char *key, int value);
bool axk_ef_get_int(const char *key, int *value);
bool axk_ef_set_float(const char *key, float value);
bool axk_ef_get_float(const char *key, float *value);

/* ABI：预编译库调用，勿改名 */
bool ef_set_u8(const char *key, uint8_t value);
bool ef_get_u8(const char *key, uint8_t *value);
bool ef_set_str(const char *key, char *str);
bool ef_get_str(const char *key, char *str, int len);

#endif /* AXK_KV_H */
