/**
 * @file      axk_factory_ota_bl602.c
 * @brief     BL602 恢复出厂 HAL 占位实现
 * @author    Master-Yang
 * @date      2026-11-30
 * @version   1.0.0
 *
 * BL602 不启用恢复出厂流程（AXK_FACTORY_RESET_ENABLE=0），本文件只为
 * 满足 app/hal/api/axk_hal_factory_ota.h 的链接契约。
 */

#include "axk_hal_factory_ota.h"

int axk_hal_factory_ota_download(void)
{
    return AXK_HAL_FACTORY_OTA_ERR_UNSUPPORTED;
}

int axk_hal_factory_ota_commit(void)
{
    return AXK_HAL_FACTORY_OTA_ERR_UNSUPPORTED;
}
