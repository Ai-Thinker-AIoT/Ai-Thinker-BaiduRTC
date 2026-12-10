/**
 * @file      axk_http_ota.h
 * @brief     BL616CL 联网 OTA 内部接口（供恢复出厂 HAL 复用）。
 * @author    Master-Yang
 * @date      2026-11-30
 * @version   1.0.0
 *
 * 本接口在芯片层内部使用，不进入 app/hal/api 契约：把现有联网 OTA 的
 * HTTP 会话、下载、校验与启动槽切换能力暴露给恢复出厂适配层，避免复制
 * 下载链路。返回值统一定义在此，HAL 适配层负责映射为对外错误码。
 */

#ifndef AXK_HTTP_OTA_BL616CL_H
#define AXK_HTTP_OTA_BL616CL_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 下载/校验返回值：0 成功，负值为错误码。 */
#define AXK_HTTP_OTA_OK               0
#define AXK_HTTP_OTA_ERR_NET          (-1)  /* 建连、收发或响应异常 */
#define AXK_HTTP_OTA_ERR_NO_PACKAGE   (-2)  /* 平台无出厂包 */
#define AXK_HTTP_OTA_ERR_BAD_PACKAGE  (-3)  /* 包头或长度不合法 */
#define AXK_HTTP_OTA_ERR_NO_SPACE     (-4)  /* 固件超出备份槽容量 */
#define AXK_HTTP_OTA_ERR_FLASH        (-5)  /* 擦除、写入或回读失败 */
#define AXK_HTTP_OTA_ERR_VERIFY       (-6)  /* MD5 校验不一致 */

/**
 * @brief  查询并下载平台登记的出厂固件到非活动 FW 槽，含整包重试与校验。
 * @param[out] fw_len 固件本体长度（成功后有效）
 * @return  AXK_HTTP_OTA_OK 成功；负值错误码
 */
int axk_http_ota_fetch_factory(uint32_t *fw_len);

/**
 * @brief  把已下载校验的 FW 备份槽切换为启动槽（不重启）。
 * @param[in] fw_len 固件本体长度
 * @return  AXK_HTTP_OTA_OK 成功；负值错误码
 */
int axk_http_ota_commit(uint32_t fw_len);

#ifdef __cplusplus
}
#endif

#endif /* AXK_HTTP_OTA_BL616CL_H */
