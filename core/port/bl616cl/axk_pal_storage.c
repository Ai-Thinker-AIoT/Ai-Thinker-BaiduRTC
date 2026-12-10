/**
 * @file      axk_pal_storage.c
 * @brief     BL616CL 键值存储 PAL — 基于 EasyFlash 后端。
 * @author    Master-Yang
 * @date      2026-07-21
 * @version   1.0.0
 */

#include <string.h>

#include "easyflash.h"

#include "axk_pal/axk_pal_storage.h"

/* EasyFlash 成功时返回 EF_NO_ERR（0），失败时返回非零值。 */

/* EasyFlash 的 set 只更新 RAM 环境，必须显式 save 才写回 flash；
 * 否则重启后读取不到（音量每次上电回到默认 70）。 */
static int axk_pal_kv_save(void)
{
    return (ef_save_env() == EF_NO_ERR) ? 0 : -1;
}

// 将字符串值存入持久化键值存储。
int axk_pal_kv_set_str(const char *key, const char *value)
{
    if (ef_set_env(key, value) != EF_NO_ERR) {
        return -1;
    }
    return axk_pal_kv_save();
}

// 从持久化键值存储中读取字符串值。
int axk_pal_kv_get_str(const char *key, char *value, size_t value_size)
{
    char *env = ef_get_env(key);
    if (env == NULL) {
        return -1;
    }
    strncpy(value, env, value_size - 1);
    value[value_size - 1] = '\0';
    return 0;
}

// 将二进制数据存入持久化键值存储。
int axk_pal_kv_set_bytes(const char *key, const void *data, size_t len)
{
    if (ef_set_env_blob(key, data, len) != EF_NO_ERR) {
        return -1;
    }
    return axk_pal_kv_save();
}

// 从持久化键值存储中读取二进制数据。
int axk_pal_kv_get_bytes(const char *key, void *data, size_t *data_size)
{
    size_t ret = ef_get_env_blob(key, data, *data_size, NULL);
    if (ret == 0) {
        return -1;
    }
    *data_size = ret;
    return 0;
}

// 将无符号 8 位整数存入持久化键值存储。
int axk_pal_kv_set_u8(const char *key, uint8_t value)
{
    if (ef_set_env_blob(key, &value, 1) != EF_NO_ERR) {
        return -1;
    }
    return axk_pal_kv_save();
}

// 从持久化键值存储中读取无符号 8 位整数。
int axk_pal_kv_get_u8(const char *key, uint8_t *value)
{
    size_t ret = ef_get_env_blob(key, value, 1, NULL);
    return (ret == 1) ? 0 : -1;
}

// 将无符号 32 位整数存入持久化键值存储。
int axk_pal_kv_set_u32(const char *key, uint32_t value)
{
    if (ef_set_env_blob(key, &value, 4) != EF_NO_ERR) {
        return -1;
    }
    return axk_pal_kv_save();
}

// 从持久化键值存储中读取无符号 32 位整数。
int axk_pal_kv_get_u32(const char *key, uint32_t *value)
{
    size_t ret = ef_get_env_blob(key, value, 4, NULL);
    return (ret == 4) ? 0 : -1;
}

/* ======================== 恢复出厂与历史遗留清理 ======================== */

#define AXK_KV_CLEANUP_FLAG "psm_cleanup"

/* 厂商 AT demo 固件写入 PSM 的配置键：产品不使用，升级后一次性清掉。
 * 键名与历史固件键表一致，勿改；新增遗留键时追加到本表。 */
static const char *const s_axk_legacy_keys[] = {
    "+SSLCRET_CACERT",
    "+SSLCRET_OWNCERT",
    "+SSLCRET_OWNPRICERT",
    "MqttClientId",
    "MqttHost",
    "MqttKeepalive",
    "MqttLWTPayload",
    "MqttLWTQos",
    "MqttLWTRetained",
    "MqttLWTTopic",
    "MqttPassword",
    "MqttPost",
    "MqttReadbuf",
    "MqttScheme",
    "MqttSendbuf",
    "MqttTcpKeepalive",
    "MqttUsername",
    "MqttVersion",
    "+BLEADVDATA",
    "+BLEAUTOCON",
    "+BLEMAC",
    "+BLERFPWR",
    "+BLERXUUID",
    "+BLESERUUID",
    "+BLETRANSENTER",
    "+BLETXUUID",
    "+SOCKETAUTOCONN",
    "+SOCKETAUTOTT",
    "+SOCKETRECVCFG",
};

// 清空全部键值：恢复出厂设置使用。
int axk_pal_kv_clear_all(void)
{
    return (lfs_kv_clear() == LFS_KV_OK) ? 0 : -1;
}

// 一次性清理厂商 AT demo 遗留键；内部标志保证只执行一次。
int axk_pal_kv_cleanup_legacy(void)
{
    char flag[4] = {0};
    size_t flag_len = 0;
    unsigned int i;
    unsigned int count = sizeof(s_axk_legacy_keys) / sizeof(s_axk_legacy_keys[0]);

    (void)lfs_kv_get_blob(AXK_KV_CLEANUP_FLAG, flag, sizeof(flag) - 1, &flag_len);
    if (flag_len > 0 && flag[0] == '1') {
        return 0;
    }

    for (i = 0; i < count; i++) {
        (void)lfs_kv_del(s_axk_legacy_keys[i]);
    }

    /* 删键先释放空间，再写标志；写失败时下次启动重试，重复删除无副作用。 */
    return (lfs_kv_set_blob(AXK_KV_CLEANUP_FLAG, "1", 1) == LFS_KV_OK) ? 0 : -1;
}
