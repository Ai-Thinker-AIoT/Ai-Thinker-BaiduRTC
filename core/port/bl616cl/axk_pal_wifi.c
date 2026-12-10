/**
 * @file      axk_pal_wifi.c
 * @brief     BL616CL WiFi PAL — MAC 地址获取。
 * @author    Master-Yang
 * @date      2026-09-11
 * @version   1.0.0
 *
 * 站点 MAC 与 WiFi 协议栈同源（芯片 eFuse 烧录值），因此在 WiFi 协议栈
 * 尚未纳入构建的阶段也可直接读取，无需等待网络组件初始化。
 */

#include "bflb_efuse.h"

#include "axk_pal/axk_pal_wifi.h"

// 读取芯片 eFuse 中烧录的站点 MAC 地址。
int axk_pal_wifi_get_mac(uint8_t mac[6])
{
    if (mac == NULL) {
        return -1;
    }
    if (bflb_efuse_read_mac_address(mac, 0) != 0) {
        return -1;
    }
    return 0;
}
