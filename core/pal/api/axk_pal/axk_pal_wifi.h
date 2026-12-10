/**
 * @file      axk_pal_wifi.h
 * @brief     WiFi 信息查询平台抽象层。
 * @author    Master-Yang
 * @date      2026-07-21
 * @version   1.0.0
 */

#ifndef AXK_PAL_WIFI_H
#define AXK_PAL_WIFI_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief 获取 WiFi 站点 MAC 地址。
 *
 *  @param[out] mac  6 字节 MAC 地址输出缓冲区。
 *  @return     返回操作状态。
 *  @retval     0    成功。
 *  @retval     -1   失败（MAC 不可用）。
 *  @note       N/A。
 *  @see        N/A。
 */
int axk_pal_wifi_get_mac(uint8_t mac[6]);

#ifdef __cplusplus
}
#endif

#endif /* AXK_PAL_WIFI_H */
