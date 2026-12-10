/**
 * @file      axk_pal_wifi.c
 * @brief     BL602 WiFi PAL — MAC 地址获取。
 * @author    Master-Yang
 * @date      2026-07-21
 * @version   1.0.0
 */

#include "wifi_mgmr_ext.h"

#include "axk_pal/axk_pal_wifi.h"

// 从 WiFi 管理器获取 WiFi 站点 MAC 地址。
int axk_pal_wifi_get_mac(uint8_t mac[6])
{
    if (wifi_mgmr_sta_mac_get(mac) != 0) {
        return -1;
    }
    return 0;
}
