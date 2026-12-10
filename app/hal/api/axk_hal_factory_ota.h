/**
 * @file      axk_hal_factory_ota.h
 * @brief     恢复出厂 HAL —— 出厂固件包下载与启动槽提交契约。
 * @author    Master-Yang
 * @date      2026-11-30
 * @version   1.0.0
 *
 * 恢复出厂需要把平台登记的出厂固件写回设备并切换启动槽。下载与校验、
 * 启动槽提交拆成两步：两者之间由 app 层完成配置清理，保证重启后直接
 * 运行出厂固件（只重启一次）。
 *
 * 约束：
 * - download 阻塞执行，内部完成整包重试；调用方需先进入 OTA 独占并停止
 *   会话业务，为下载让出网络与 CPU；
 * - commit 只接受同一次启动内 download 成功后的调用；
 * - 下载只写 FW 分区的非活动槽，不碰当前运行槽与 media。
 */

#ifndef AXK_HAL_FACTORY_OTA_H
#define AXK_HAL_FACTORY_OTA_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 返回值约定：0 成功，负值为错误码。 */
#define AXK_HAL_FACTORY_OTA_OK               0
#define AXK_HAL_FACTORY_OTA_ERR_UNSUPPORTED  (-1)  /* 目标芯片不支持 */
#define AXK_HAL_FACTORY_OTA_ERR_NET          (-2)  /* 建连、收发或响应异常 */
#define AXK_HAL_FACTORY_OTA_ERR_NO_PACKAGE   (-3)  /* 平台无出厂包 */
#define AXK_HAL_FACTORY_OTA_ERR_BAD_PACKAGE  (-4)  /* 包头或长度不合法 */
#define AXK_HAL_FACTORY_OTA_ERR_NO_SPACE     (-5)  /* 固件超出备份槽容量 */
#define AXK_HAL_FACTORY_OTA_ERR_FLASH        (-6)  /* 擦除、写入或回读失败 */
#define AXK_HAL_FACTORY_OTA_ERR_VERIFY       (-7)  /* MD5 校验不一致 */
#define AXK_HAL_FACTORY_OTA_ERR_NOT_READY    (-8)  /* 未完成有效下载 */
#define AXK_HAL_FACTORY_OTA_ERR_COMMIT       (-9)  /* 启动槽切换失败 */

/**
 * @brief  下载平台登记的出厂固件到非活动 FW 槽并校验（阻塞）。
 *
 * 请求参数使用产品 Key、设备 MAC 与当前固件版本；不解析目标版本，
 * 平台返回什么就下载什么。
 *
 * @return  AXK_HAL_FACTORY_OTA_OK 成功；负值为上列错误码
 */
int axk_hal_factory_ota_download(void);

/**
 * @brief  把本次已下载校验的备份槽切换为启动槽；不重启。
 *
 * 须在同一次启动内、download 成功之后调用。切换前清除与 FW 备份槽
 * 重叠的 mfg 分区条目。
 *
 * @return  AXK_HAL_FACTORY_OTA_OK 成功；负值错误码
 */
int axk_hal_factory_ota_commit(void);

#ifdef __cplusplus
}
#endif

#endif /* AXK_HAL_FACTORY_OTA_H */
