/**
 * @file      axk_factory_ota_bl616cl.c
 * @brief     BL616CL 恢复出厂 HAL 实现（出厂固件下载与启动槽提交）
 * @author    Master-Yang
 * @date      2026-11-30
 * @version   1.0.0
 *
 * 实现 app/hal/api/axk_hal_factory_ota.h 契约，内部复用联网 OTA 的
 * HTTP 会话与校验链路（axk_http_ota.h）。下载长度暂存在本层，供同一次
 * 启动内的 commit 使用；跨重启不保留。
 */

#include <stdint.h>

#include "axk_http_ota.h"
#include "axk_hal_factory_ota.h"

/* download 成功后的固件长度；0 表示本次启动尚无有效下载 */
static uint32_t s_factory_fw_len;

/**
 * @brief 把芯片层下载错误码映射为 HAL 对外错误码。
 */
static int axk_factory_ota_map_error(int rc)
{
    switch (rc) {
    case AXK_HTTP_OTA_OK:
        return AXK_HAL_FACTORY_OTA_OK;
    case AXK_HTTP_OTA_ERR_NO_PACKAGE:
        return AXK_HAL_FACTORY_OTA_ERR_NO_PACKAGE;
    case AXK_HTTP_OTA_ERR_BAD_PACKAGE:
        return AXK_HAL_FACTORY_OTA_ERR_BAD_PACKAGE;
    case AXK_HTTP_OTA_ERR_NO_SPACE:
        return AXK_HAL_FACTORY_OTA_ERR_NO_SPACE;
    case AXK_HTTP_OTA_ERR_VERIFY:
        return AXK_HAL_FACTORY_OTA_ERR_VERIFY;
    case AXK_HTTP_OTA_ERR_FLASH:
        return AXK_HAL_FACTORY_OTA_ERR_FLASH;
    case AXK_HTTP_OTA_ERR_NET:
    default:
        return AXK_HAL_FACTORY_OTA_ERR_NET;
    }
}

int axk_hal_factory_ota_download(void)
{
    uint32_t fw_len = 0;
    int rc;

    s_factory_fw_len = 0;
    rc = axk_http_ota_fetch_factory(&fw_len);
    if (rc != AXK_HTTP_OTA_OK) {
        return axk_factory_ota_map_error(rc);
    }
    s_factory_fw_len = fw_len;
    return AXK_HAL_FACTORY_OTA_OK;
}

int axk_hal_factory_ota_commit(void)
{
    if (s_factory_fw_len == 0) {
        return AXK_HAL_FACTORY_OTA_ERR_NOT_READY;
    }
    if (axk_http_ota_commit(s_factory_fw_len) != AXK_HTTP_OTA_OK) {
        return AXK_HAL_FACTORY_OTA_ERR_COMMIT;
    }
    return AXK_HAL_FACTORY_OTA_OK;
}
