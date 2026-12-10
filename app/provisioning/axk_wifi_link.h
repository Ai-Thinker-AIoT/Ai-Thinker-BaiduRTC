/**
 * @file      axk_wifi_link.h
 * @brief     Wi-Fi 连接状态机与断线重连接口
 * @author    Master-Yang
 * @date      2026-11-27
 * @version   2.0.0
 *
 * 配网方式无关的联网公共设施：WiFi 事件回调、断线重连状态机（按真实连接
 * 尝试计数、退避重连、提示音调度）、上电网络初始化。原实现位于
 * blufi_main.c，因 616CL 关闭蓝牙栈后 blufi_main.c 不再参与编译，
 * 公共部分拆出独立成模块。蓝牙配网层经 axk_wifi_link_hooks_t 注入自身
 * 状态与收尾回调，不注册时本模块按纯网页配网/常规联网语义运行。
 */

#ifndef AXK_WIFI_LINK_H
#define AXK_WIFI_LINK_H

#include <stdbool.h>
#include <stdint.h>

/* WiFi 连接状态全局（OTA 指示等模块 extern 读取），监督内同步维护 */
extern uint8_t g_wifi_sta_is_connected;

/* 蓝牙配网接入钩子：全部可为 NULL；prov_active 返回真时，断线事件按
 * "蓝牙配网进行中"语义处理（失败播报交由蓝牙流程），其余回调用于
 * 配网收尾与扫描结果上报。 */
typedef struct {
    bool (*prov_active)(void);  /* 蓝牙配网进行中（读取配网状态标记） */
    void (*on_got_ip)(void);    /* 联网取得 IP 后的配网收尾 */
    void (*on_scan_done)(void); /* 扫描完成后的配网结果上报 */
} axk_wifi_link_hooks_t;

/**
 * @brief  注册蓝牙配网接入钩子（BLUFI 启动时调用，重复注册覆盖旧值）。
 */
void axk_wifi_link_set_hooks(const axk_wifi_link_hooks_t *hooks);

/**
 * @brief  发布状态文本事件（MCP 渲染）。
 */
void axk_wifi_link_publish_status(const char *text);

/**
 * @brief  断线重连状态机复位：清零尝试计数与提示音标志（配网启动时调用，
 *         使新凭据拥有完整的重连次数）。
 */
void axk_wifi_link_retry_reset(void);

/**
 * @brief  上电网络初始化：有已存配置则自动联网；无配置仅播提示并
 *         初始化 WiFi 栈，等待用户语音主动进入配网模式。
 */
void axk_wifi_provision_entry(void);

/**
 * @brief  让断线重连状态机接管联网（配网流程收尾时调用）。
 *
 * 配网流程会断开既有网络并占用射频，其间状态机处于 PROV，不会发起连接。
 * 收尾时必须显式续接：已联网时直接回到 ONLINE，未联网时按已保存凭据重新
 * 发起首次连接。
 */
void axk_wifi_reconnect_resume(void);

/**
 * @brief  暂停断线重连状态机（网页配网进入/忘记网络等场景）。
 *
 * 进入 PROV 后不再发起连接，清零尝试计数；与 axk_wifi_reconnect_resume()
 * 成对使用，由 resume 退出 PROV。
 */
void axk_wifi_reconnect_pause(void);

#endif /* AXK_WIFI_LINK_H */
