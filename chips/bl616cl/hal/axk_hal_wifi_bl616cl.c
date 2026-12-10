/**
 * @file      axk_hal_wifi_bl616cl.c
 * @brief     BL616CL WiFi HAL 实现
 * @author    Master-Yang
 * @date      2026-09-12
 * @version   1.0.0
 *
 * 实现 app/hal/api/axk_hal_wifi.h 契约。无线协议栈支持两条适配层：
 * - CONFIG_WL80211：厂商给 BL616CL 推荐的 wl80211 适配层（默认）；
 * - CONFIG_FHOST：旧的 FHOST 适配层（回退路径）。
 *
 * 事件交付：协议栈经 async_event 上报事件，事件循环由厂商适配层在定时器服务任务
 * 中执行且调度器处于挂起状态。本层在事件上下文中只做事件翻译并写入队列，业务回调
 * 统一由本层事件任务在普通任务上下文调用。
 *
 * 连接状态权威值由 app 维护，本层 is_connected 仅供启动同步；扫描结果缓存在本层，
 * SCAN_DONE 事件携带数量，结果按需读取。
 */

#include <stdbool.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>

#include "FreeRTOS.h"
#include "queue.h"
#include "task.h"
#include "timers.h"

#include <lwip/ip4_addr.h>
#include <lwip/dns.h>       /* dns_getserver/dns_setserver：配网期保护设备自身解析 */
#include <lwip/ip_addr.h>   /* ip_addr_cmp/ip_addr_isany/ipaddr_ntoa */

#include "bflb_efuse.h"

#include <lwip/netif.h>

#include "async_event.h"
#include "dhcp_server.h"   /* dhcpd_add_dns_server：向终端下发 DNS */
#if defined(CONFIG_WL80211)
#include "wl80211.h"       /* wl80211_init / wl80211_glb：WL80211 适配层入口 */
#else
#include "fhost.h"         /* fhost_to_net_if：按 VIF 取 lwip 网卡 */
#include "fhost_api.h"
#include "fhost_wpa.h"     /* fhost_wpa_disable_network / remove_vif：摘除 STA 侧已保存网络 */
#endif
#include "macsw.h"
#include "macsw_plat.h"
#include "rfparam_adapter.h"
#include "wifi_mgmr.h"
#include "wifi_mgmr_ext.h"

#include "axk_hal_wifi.h"

/* 扫描结果缓存上限：页面最多列 16 条，留 4 条余量给已保存网络与过滤项。
 * 收集阶段按 RSSI 保留最强项，避免被 BSSID 顺序截断。 */
#define AXK_WIFI_SCAN_MAX 20

/* 事件队列长度与事件任务栈（字） */
#define AXK_WIFI_EVT_QUEUE_LEN  16
#define AXK_WIFI_EVT_TASK_STACK 2048
#define AXK_WIFI_EVT_TASK_PRIO  10

/* 协议栈固件启动任务的栈（字）与优先级 */
#define AXK_WIFI_FW_TASK_STACK 1024
#define AXK_WIFI_FW_TASK_PRIO  10

/* 等待协议栈就绪的上限与轮询间隔：厂商要求管理任务启动后才能下发连接与扫描 */
#define AXK_WIFI_READY_TIMEOUT_MS 5000
#define AXK_WIFI_READY_POLL_MS    50

/* 已注册事件回调与参数 */
static axk_hal_wifi_evt_cb_t s_evt_cb;
static void *s_evt_arg;

/* 事件队列：协议栈上下文只投递，事件任务负责交付业务回调 */
static QueueHandle_t s_evt_queue;

/* 协议栈就绪标志（管理任务已启动） */
static volatile bool s_stack_ready;

/* 主动断开标记：用于区分业务主动断开与链路异常 */
static volatile bool s_user_disconnect;

/* 热点侧已关联终端数：由协议栈的终端加入/离开事件维护，供配网避让扫描 */
static volatile uint8_t s_ap_sta_count;

/* 热点运行标志：启动/停止路径与 AP_STARTED/AP_STOPPED 事件共用 */
static bool s_ap_running;

/* 最近一次 STA 断开事件与停热点事件的时刻。AP 与 STA 都占用射频，
 * 起热点前若 STA 尚未收尾、或停热点后立刻连 STA，芯片会在两条信道间
 * 来回切换，会让发送端聚合窗口失步（ba_agg SN out of window）。
 * 本实验在切换前后各留固定收尾窗口。 */
static volatile TickType_t s_sta_disc_tick;
static volatile TickType_t s_ap_stop_tick;

/* 最近一次 AP_STARTED 事件标志：启动是异步的，必须等事件而不是只看返回值。 */
static volatile bool s_ap_started;

/* 热点启动后向终端下发 DNS（定义见后）：事件回调与启动路径都会调用 */
static void ap_publish_dns(void);

/* 协议栈未给出码值时的哨兵：接入进行中会取该值，不能当作失败码 */
#define AXK_WIFI_CODE_UNSET 0xFFFFu

/* 本层初始化标志 */
static bool s_inited;

/* 扫描结果缓存 */
static axk_hal_wifi_ap_t s_scan_aps[AXK_WIFI_SCAN_MAX];
static int s_scan_count;

/* 扫描进行标志：驱动漏报 SCAN_DONE 时按超时自行释放，避免调用方永久等待 */
#define AXK_WIFI_SCAN_BUSY_TIMEOUT_MS 15000
static volatile bool s_scan_busy;
static volatile uint32_t s_scan_busy_tick;

/**
 * @brief 将平台认证类型映射为芯片无关认证类型。
 */
static uint8_t map_authmode(uint8_t auth)
{
    switch (auth) {
        case WIFI_EVENT_BEACON_IND_AUTH_OPEN:
            return 0;
        case WIFI_EVENT_BEACON_IND_AUTH_WEP:
            return 1;
        case WIFI_EVENT_BEACON_IND_AUTH_WPA_PSK:
            return 2;
        case WIFI_EVENT_BEACON_IND_AUTH_WPA2_PSK:
        case WIFI_EVENT_BEACON_IND_AUTH_WPA_WPA2_PSK:
        case WIFI_EVENT_BEACON_IND_AUTH_WPA2_PSK_WPA3_SAE:
            return 3;
        default:
            return 4;
    }
}

/**
 * @brief 扫描结果收集回调：逐个写入缓存。
 */
static void scan_item_collect(void *env, void *arg, wifi_mgmr_scan_item_t *item)
{
    axk_hal_wifi_ap_t *aps = (axk_hal_wifi_ap_t *)env;
    axk_hal_wifi_ap_t *dst;
    int len;
    int slot;

    (void)arg;
    if (item == NULL) {
        return;
    }

    /* 驱动按 BSSID 序遍历。缓存未满直接追加；已满则与当前最弱项比较，
     * 只有更强才替换。先收满再排序会把强信号 AP 在收集中丢掉。 */
    if (s_scan_count < AXK_WIFI_SCAN_MAX) {
        slot = s_scan_count++;
    } else {
        int weakest = 0;
        int i;

        for (i = 1; i < AXK_WIFI_SCAN_MAX; i++) {
            if (aps[i].rssi < aps[weakest].rssi) {
                weakest = i;
            }
        }
        if (item->rssi <= aps[weakest].rssi) {
            return;   /* 不强于当前最弱项：丢弃 */
        }
        slot = weakest;
    }

    dst = &aps[slot];
    memset(dst, 0, sizeof(*dst));
    len = item->ssid_len < (int)(sizeof(dst->ssid) - 1) ? item->ssid_len : (int)(sizeof(dst->ssid) - 1);
    if (len > 0) {
        memcpy(dst->ssid, item->ssid, (size_t)len);
    }
    memcpy(dst->bssid, item->bssid, sizeof(dst->bssid));
    dst->rssi = item->rssi;
    dst->channel = item->channel;
    dst->authmode = map_authmode(item->auth);
    dst->enterprise = (item->auth == WIFI_EVENT_BEACON_IND_AUTH_WPA_ENT);
}

/**
 * @brief 扫描结果按 RSSI 降序排序。
 *
 * WL80211 的 scan_ap_all 按 BSSID 序遍历，而配网页只取缓存前 N 条再排序；
 * 不先按信号排序会把强信号 AP 截掉。
 */
static void scan_sort_by_rssi(void)
{
    int i;

    for (i = 1; i < s_scan_count; i++) {
        axk_hal_wifi_ap_t key = s_scan_aps[i];
        int j = i - 1;

        while (j >= 0 && s_scan_aps[j].rssi < key.rssi) {
            s_scan_aps[j + 1] = s_scan_aps[j];
            j--;
        }
        s_scan_aps[j + 1] = key;
    }
}

/**
 * @brief 调用业务回调（普通任务上下文）。
 */
static void evt_publish(axk_hal_wifi_evt_t evt, axk_hal_wifi_disc_reason_t reason, int ap_count)
{
    axk_hal_wifi_evt_info_t info;

    if (s_evt_cb == NULL) {
        return;
    }
    info.evt = evt;
    info.reason = reason;
    info.ap_count = ap_count;
    s_evt_cb(&info, s_evt_arg);
}

/**
 * @brief 事件任务：交付业务回调，扫描完成后填充结果缓存。
 */
static void wifi_evt_task(void *param)
{
    axk_hal_wifi_evt_info_t info;

    (void)param;
    for (;;) {
        if (xQueueReceive(s_evt_queue, &info, portMAX_DELAY) != pdTRUE) {
            continue;
        }
        if (info.evt == AXK_HAL_WIFI_EVT_SCAN_DONE) {
            s_scan_count = 0;
            wifi_mgmr_scan_ap_all(s_scan_aps, NULL, scan_item_collect);
            scan_sort_by_rssi();
            /* 缓存就绪后再清忙标志：调用方看到“空闲”时结果已经可读，
             * 不会拿到收集到一半的列表。 */
            s_scan_busy = false;
            info.ap_count = s_scan_count;
        }
        evt_publish(info.evt, info.reason, info.ap_count);
    }
}

/**
 * @brief 协议栈事件回调：运行在定时器服务任务且调度器挂起，仅做翻译与投递。
 */
static void wifi_sdk_evt_cb(async_input_event_t event, void *private_data)
{
    axk_hal_wifi_evt_info_t info;

    (void)private_data;
    info.evt = AXK_HAL_WIFI_EVT_CONNECTING;
    info.reason = AXK_HAL_WIFI_DISC_NONE;
    info.ap_count = -1;

    switch (event->code) {
        case CODE_WIFI_ON_INIT_DONE:
#if !defined(CONFIG_WL80211)
            wifi_mgmr_task_start();
#endif
            return;
        case CODE_WIFI_ON_MGMR_DONE:
            s_stack_ready = true;
            return;
        case CODE_WIFI_ON_CONNECTING:
            info.evt = AXK_HAL_WIFI_EVT_CONNECTING;
            break;
        case CODE_WIFI_ON_CONNECTED:
            s_user_disconnect = false;
            info.evt = AXK_HAL_WIFI_EVT_CONNECTED;
            break;
        case CODE_WIFI_ON_GOT_IP:
#if defined(CONFIG_WL80211)
            /* WL80211 在地址获得时投递 value=1、地址丢失时投递 0：
             * 不能把“地址丢失”当成“联网成功”上报 */
            if (event->value == 0) {
                return;
            }
#endif
            info.evt = AXK_HAL_WIFI_EVT_GOT_IP;
            break;
        case CODE_WIFI_ON_DISCONNECT:
            s_sta_disc_tick = xTaskGetTickCount();
            info.evt = AXK_HAL_WIFI_EVT_DISCONNECTED;
            info.reason = s_user_disconnect ? AXK_HAL_WIFI_DISC_USER : AXK_HAL_WIFI_DISC_FAILED;
            /* 主动断开标志只标记本次断开：清掉后，协议栈后续重试失败按真实
             * 失败上报，避免一次用户断开后所有事件都被当成主动断开。 */
            s_user_disconnect = false;
            break;
        case CODE_WIFI_ON_SCAN_DONE:
            info.evt = AXK_HAL_WIFI_EVT_SCAN_DONE;
            break;
        case CODE_WIFI_ON_AP_STARTED:
            /* 热点启动完成时 DHCP 服务已就绪，此时把热点地址作为 DNS 下发给终端
             * （启动调用点早于服务就绪，可能加不进去，故两处都试；重复添加被忽略） */
            s_ap_started = true;
            ap_publish_dns();
            return;
        case CODE_WIFI_ON_AP_STOPPED:
            /* 协议栈异步停掉热点时同步本层状态，避免下次 ap_start 误判“已在运行” */
            s_ap_running = false;
            s_ap_sta_count = 0;
            s_ap_stop_tick = xTaskGetTickCount();
            return;
        case CODE_WIFI_ON_AP_STA_ADD:
            /* 终端刚加入：此时 DHCP 服务必定已就绪，补一次 DNS 下发
             * （启动路径调用可能早于服务创建），随后客户端会带上该 DNS */
            ap_publish_dns();
            if (s_ap_sta_count < 0xFF) {
                s_ap_sta_count++;
            }
            return;
        case CODE_WIFI_ON_AP_STA_DEL:
            if (s_ap_sta_count > 0) {
                s_ap_sta_count--;
            }
            return;
        default:
            return;
    }

    /* 队列满时丢弃旧事件：状态变化通知以最新状态为准。GOT_IP 不能丢，
     * 否则业务层会停在“正在连接”直到下一次超时；为它腾出最旧的位置。 */
    if (xQueueSend(s_evt_queue, &info, 0) != pdTRUE &&
        info.evt == AXK_HAL_WIFI_EVT_GOT_IP) {
        axk_hal_wifi_evt_info_t dropped;
        (void)xQueueReceive(s_evt_queue, &dropped, 0);
        (void)xQueueSend(s_evt_queue, &info, 0);
    }
}

/**
 * @brief 补发协议栈未上报的连接事件。
 *
 * 本芯片的无线协议栈在 STA 关联阶段不产生"正在连接"事件，上层据此下发的
 * 连接提示音不会触发。连接发起处调用本接口补齐该事件。
 */
static void axk_wifi_post_connecting(void)
{
    axk_hal_wifi_evt_info_t info;

    if (s_evt_queue == NULL) {
        return;
    }
    info.evt = AXK_HAL_WIFI_EVT_CONNECTING;
    info.reason = AXK_HAL_WIFI_DISC_NONE;
    info.ap_count = -1;
    (void)xQueueSend(s_evt_queue, &info, 0);
}

/**
 * @brief 协议栈固件与主机侧初始化任务。
 */
#if defined(CONFIG_WL80211) && !defined(CONFIG_SYSINIT)
/**
 * @brief 异步事件循环的抽水回调（wl80211 路径）。
 *
 * 事件由驱动在中断或其他任务上下文投递，此处挂到定时器守护任务上执行，
 * 使事件回调与 wl80211 内部状态在任务上下文串行处理。
 */
static void axk_wifi_async_evt_pump(void *arg1, uint32_t arg2)
{
    (void)arg1;
    (void)arg2;

    vTaskSuspendAll();
    async_event_loop();
    xTaskResumeAll();
}

/**
 * @brief 异步事件循环的唤醒回调（wl80211 路径）。
 *
 * wl80211 初始化期间即会投递事件，若此时未注册唤醒回调将调用空指针；
 * 上游示例对同一顺序有相同说明，故在 wl80211_init() 之前完成注册。
 */
static void axk_wifi_async_evt_wake(void)
{
    BaseType_t xReturn;
    TickType_t wait = portMAX_DELAY;

    if (xTimerGetTimerDaemonTaskHandle() == xTaskGetCurrentTaskHandle()) {
        wait = 0;
    }
    xReturn = xTimerPendFunctionCall(axk_wifi_async_evt_pump, (void *)NULL, 0, wait);
    configASSERT(xReturn == pdPASS);
}
#endif

#if !defined(CONFIG_SYSINIT)
static void wifi_fw_task(void *param)
{
    (void)param;
    wifi_task_create();
#if defined(CONFIG_WL80211)
    /* wl80211 适配层：事件循环 → 驱动 → 连接管理器，顺序与上游示例一致。
     * wl80211_init() 之前必须注册事件唤醒回调，否则初始化期间投递的事件会解引用空指针。 */
    async_event_init(axk_wifi_async_evt_wake);
    vTaskDelay(pdMS_TO_TICKS(500));
    wl80211_init();
    wifi_mgmr_init();
#else
    fhost_init();
#endif
    vTaskDelete(NULL);
}
#endif

/**
 * @brief 等待协议栈就绪（平台管理任务已启动）。
 */
static bool wait_stack_ready(void)
{
    uint32_t waited = 0;

    while (!s_stack_ready && waited < AXK_WIFI_READY_TIMEOUT_MS) {
        vTaskDelay(pdMS_TO_TICKS(AXK_WIFI_READY_POLL_MS));
        waited += AXK_WIFI_READY_POLL_MS;
    }
    return s_stack_ready;
}

/**
 * @brief 初始化 WiFi 子系统并注册事件回调（HAL 契约）。
 */
int axk_hal_wifi_init(axk_hal_wifi_evt_cb_t cb, void *arg)
{
    if (cb == NULL) {
        return -1;
    }

    /* 重复初始化只更新回调：配网收尾会再次调用本接口 */
    s_evt_cb = cb;
    s_evt_arg = arg;
    if (s_inited) {
        return 0;
    }

    /* PHY / RF 参数加载：老 SDK 由应用在协议栈启动前完成；SDK v2.3.39 的
     * SYSINIT 未覆盖 WL80211 的 RF 初始化，此处仍需执行（驱动在连接时取用）。 */
    if (rfparam_init(0, NULL, 0) != 0) {
        return -2;
    }

    s_evt_queue = xQueueCreate(AXK_WIFI_EVT_QUEUE_LEN, sizeof(axk_hal_wifi_evt_info_t));
    if (s_evt_queue == NULL) {
        return -3;
    }
    if (xTaskCreate(wifi_evt_task, "axk_wifi_evt", AXK_WIFI_EVT_TASK_STACK, NULL,
                    AXK_WIFI_EVT_TASK_PRIO, NULL) != pdPASS) {
        vQueueDelete(s_evt_queue);
        s_evt_queue = NULL;
        return -4;
    }

    async_register_event_filter(EV_WIFI, wifi_sdk_evt_cb, NULL);

#if defined(CONFIG_SYSINIT)
    /* SDK v2.3.39 起，SYSINIT 已在 main() 之前完成 Wi-Fi 固件、TCP/IP、
     * wl80211 与事件循环初始化，应用不再创建初始化任务。兼容事件
     * CODE_WIFI_ON_MGMR_DONE 在 main() 返回时一次性发完，应用侧此时才
     * 注册过滤器（等开机提示音播完）必然错过，故就绪状态直接置位。 */
    s_stack_ready = true;
#else
    if (xTaskCreate(wifi_fw_task, "axk_wifi_fw", AXK_WIFI_FW_TASK_STACK, NULL,
                    AXK_WIFI_FW_TASK_PRIO, NULL) != pdPASS) {
        return -5;
    }
#endif

    s_inited = true;
    return 0;
}

/**
 * @brief 反初始化 WiFi 子系统（HAL 契约）。
 */
int axk_hal_wifi_deinit(void)
{
    s_evt_cb = NULL;
    async_unregister_event_filter(EV_WIFI, wifi_sdk_evt_cb, NULL);
    return 0;
}

/**
 * @brief 以 STA 模式连接指定 AP（HAL 契约）。
 */
int axk_hal_wifi_sta_connect(const char *ssid, const char *pwd)
{
    if (ssid == NULL || ssid[0] == '\0') {
        return -1;
    }
    if (!s_inited) {
        return -2;
    }
    if (!wait_stack_ready()) {
        return -3;
    }

    /* 实验：停热点后 2 s 内不连 STA，等协议栈退出热点信道的收尾落地。 */
    if (s_ap_stop_tick != 0) {
        TickType_t elapsed = xTaskGetTickCount() - s_ap_stop_tick;
        TickType_t settle = pdMS_TO_TICKS(2000);

        if (elapsed < settle) {
            vTaskDelay(settle - elapsed);
        }
    }

    s_user_disconnect = false;
#if defined(CONFIG_WL80211)
    /* 清零上一次尝试留下的原始 802.11 码值：WL80211 没有 FHOST 的
     * wifi_mgmr_sta_info_upatestatus()，直接清驱动全局，避免读到旧失败码。 */
    wl80211_glb.status_code = 0;
    wl80211_glb.reason_code = 0;
    {
        wifi_mgmr_sta_connect_params_t cp;

        memset(&cp, 0, sizeof(cp));
        snprintf(cp.ssid, sizeof(cp.ssid), "%s", ssid);
        if (pwd != NULL) {
            snprintf(cp.key, sizeof(cp.key), "%s", pwd);
        }
        cp.pmf_cfg = 0;
        cp.use_dhcp = 1;    /* 连上后由协议栈自动发起 DHCP */
        if (wifi_mgmr_sta_connect(&cp) != 0) {
            return -4;
        }
    }
#else
    /* 清零上一次尝试留下的码值：协议栈只在接入状态机推进时写入码值，
     * 若不清零，重复的同一种失败（例如同一个错误口令再试一次）写入的值与旧值相同，
     * 就无法据此判定本次尝试的结果，只能退回等满超时。 */
    wifi_mgmr_sta_info_upatestatus(WLAN_FW_SUCCESSFUL, 0);
    /* use_dhcp = 1：连上后由协议栈自动发起 DHCP */
    if (wifi_sta_connect(ssid, pwd, NULL, NULL, 0, 0, 0, 1) != 0) {
        return -4;
    }
#endif
    axk_wifi_post_connecting();
    return 0;
}

/**
 * @brief 断开当前 STA 连接（HAL 契约）。
 *
 * 除断开链路外，**同时摘掉 STA 这侧已保存的网络**：协议栈的 wifi_sta_disconnect()
 * 在"未关联"时是空转（只打印后返回错误），那张"已保存网络"的牌会留在协议栈里，
 * 配网期间它会被自行关联回去。摘除只影响本机协议栈里的网络配置，flash 里的凭据
 * 不动，配网收尾或重连任务会用凭据重新下发。
 */
int axk_hal_wifi_sta_disconnect(void)
{
    s_user_disconnect = true;
#if defined(CONFIG_WL80211)
    /* WL80211 的 disconnect_tsk 在 autoconnect 开启时会用 last_connect_params
     * 立刻重连；必须先关自动重连再断开，才能达到 FHOST 摘除已保存网络的效果。 */
    wifi_mgmr_sta_autoconnect_disable();
    (void)wifi_mgmr_sta_disconnect();
#else
    wifi_sta_disconnect();
    (void)fhost_wpa_disable_network(MGMR_VIF_STA);
    (void)fhost_wpa_remove_vif(MGMR_VIF_STA);
#endif
    return 0;
}

/**
 * @brief 启用/禁用自动重连（HAL 契约）。
 */
int axk_hal_wifi_sta_autoconnect(bool enable)
{
    if (enable) {
        wifi_mgmr_sta_autoconnect_enable();
    } else {
        wifi_mgmr_sta_autoconnect_disable();
    }
    return 0;
}

/**
 * @brief 查询链路是否已连接（HAL 契约，供启动同步）。
 */
bool axk_hal_wifi_sta_is_connected(void)
{
    if (!s_inited || !s_stack_ready) {
        return false;
    }
#if defined(CONFIG_WL80211)
    /* WL80211 在断开/延迟连接事件窗口里可能保留 link_up=1，但
     * last_connect_params 已为空；此时任何 SSID/BSSID/口令 getter 都会
     * assert。没有连接参数就不算可用连接，交上层按断开处理。 */
    if (wl80211_glb.last_connect_params == NULL) {
        return false;
    }
#endif
    return wifi_mgmr_sta_state_get() != 0;
}

/**
 * @brief 获取 STA MAC 地址（HAL 契约）。
 *
 * 协议栈就绪后取协议栈当前值；就绪前直接读 eFuse，二者同源，
 * 保证开机横幅在无线初始化前即可取得设备标识。
 */
int axk_hal_wifi_get_mac(uint8_t mac[6])
{
    if (mac == NULL) {
        return -1;
    }
    if (s_stack_ready && wifi_mgmr_sta_mac_get(mac) == 0) {
        return 0;
    }
    if (bflb_efuse_read_mac_address(mac, 0) != 0) {
        return -2;
    }
    return 0;
}

/**
 * @brief 获取当前 STA 信号强度（HAL 契约）。
 */
int axk_hal_wifi_get_rssi(int *rssi)
{
    if (rssi == NULL) {
        return -1;
    }
    if (!s_inited || !s_stack_ready) {
        return -2;
    }
    if (wifi_mgmr_sta_rssi_get(rssi) != 0) {
        return -3;
    }
    return 0;
}

/**
 * @brief 获取 STA 当前 IPv4 地址（HAL 契约，点分十进制）。
 */
int axk_hal_wifi_get_ip(char *ip_str, size_t len)
{
    ip4_addr_t ip;

    if (ip_str == NULL || len == 0) {
        return -1;
    }
    if (!s_inited || !s_stack_ready) {
        return -2;
    }

    memset(&ip, 0, sizeof(ip));
#if defined(CONFIG_WL80211)
    {
        uint32_t mask = 0;
        uint32_t gw = 0;
        uint32_t dns = 0;
        /* WL80211 的实现会解引用全部四个输出，必须给有效缓冲 */
        if (wifi_mgmr_sta_ip_get(&ip.addr, &mask, &gw, &dns) != 0) {
            return -3;
        }
    }
#else
    if (wifi_sta_ip4_addr_get(&ip.addr, NULL, NULL, NULL) != 0) {
        return -3;
    }
#endif
    if (ip.addr == 0) {
        return -4;
    }
    snprintf(ip_str, len, "%s", ip4addr_ntoa(&ip));
    return 0;
}

/**
 * @brief 启动异步扫描（HAL 契约）。
 */
int axk_hal_wifi_scan_start(void)
{
    wifi_mgmr_scan_params_t config;

    if (!s_inited) {
        return -1;
    }
    if (!wait_stack_ready()) {
        return -2;
    }
    /* 已有扫描在跑时不能清结果树：清掉会让正在进行的扫描丢失已收结果 */
    if (axk_hal_wifi_scan_is_busy()) {
        return -4;
    }

    /* WL80211 的扫描结果树跨扫描累积：不清空时，已关闭的热点会一直留在
     * 列表里，页面反复刷新也删不掉。每次新扫描前清空，结果只保留本次
     * 扫描看到的网络（与 SDK 自带 scan 命令的 keep=0 行为一致）。 */
    (void)wifi_mgmr_sta_scanlist_free();

    /* 全零参数即全信道主动扫描 */
    memset(&config, 0, sizeof(config));
    /* 先置忙再下发：SCAN_DONE 可能在调用返回前就被投递，后置位会把完成事件
     * 误判成“扫描仍在进行”。下发失败时立即清掉。 */
    s_scan_busy_tick = xTaskGetTickCount();
    s_scan_busy = true;
    if (wifi_mgmr_sta_scan(&config) != 0) {
        s_scan_busy = false;
        return -3;
    }
    return 0;
}

/**
 * @brief 查询扫描是否仍在进行（HAL 契约）。
 */
bool axk_hal_wifi_scan_is_busy(void)
{
    if (!s_scan_busy) {
        return false;
    }
    if ((xTaskGetTickCount() - s_scan_busy_tick) * portTICK_PERIOD_MS >=
        AXK_WIFI_SCAN_BUSY_TIMEOUT_MS) {
        s_scan_busy = false;   /* 驱动漏报 SCAN_DONE：超时后按空闲处理 */
        return false;
    }
    return true;
}

/**
 * @brief 获取扫描结果（HAL 契约，SCAN_DONE 后调用）。
 */
int axk_hal_wifi_scan_get_results(axk_hal_wifi_ap_t *aps, int max_count)
{
    int n;

    if (aps == NULL || max_count <= 0) {
        return -1;
    }
    n = (s_scan_count < max_count) ? s_scan_count : max_count;
    memcpy(aps, s_scan_aps, sizeof(axk_hal_wifi_ap_t) * (size_t)n);
    return n;
}

int axk_hal_wifi_get_ssid(char *ssid, size_t len)
{
    char cur[MGMR_SSID_LEN + 1];

    if (ssid == NULL || len == 0) {
        return -1;
    }
    ssid[0] = '\0';
    if (!s_inited) {
        return -2;
    }
    if (!axk_hal_wifi_sta_is_connected()) {
        return -3;   /* 未关联：没有"当前网络" */
    }

    memset(cur, 0, sizeof(cur));
#if defined(CONFIG_WL80211)
    /* 防二次拦截：即使 is_connected 因其他路径放宽，也不让 SDK getter
     * 在 last_connect_params 为空时走到 assert。 */
    if (wl80211_glb.last_connect_params == NULL) {
        return -4;
    }
    {
        wifi_mgmr_connect_ind_stat_info_t st;

        memset(&st, 0, sizeof(st));
        if (wifi_mgmr_sta_connect_ind_stat_get(&st) != 0 || st.ssid[0] == '\0') {
            return -4;
        }
        snprintf(cur, sizeof(cur), "%s", st.ssid);
    }
#else
    if (wifi_mgmr_sta_ssid_get(cur) != 0 || cur[0] == '\0') {
        return -4;
    }
#endif
    if (strlen(cur) >= len) {
        return -5;   /* 缓冲不足：不截断返回，避免上层拿到不完整的网络名 */
    }
    strcpy(ssid, cur);
    return 0;
}

/* ======================== 接入结果查询（供配网判定失败原因） ======================== */

/*
 * 归一化映射：协议栈在处理认证/关联时会把接入状态码与原因码交给 wifi_mgmr，
 * 本函数把它读出来归一化。FHOST 读 wifi_mgmr_stat_info；WL80211 读
 * wifi_mgmr_sta_info_status_code_get()/reason_code_get()（同为 WLAN_FW_* 码）。
 * 判据：
 *   - 有明确码值      → 对方给了答复，本次接入被拒绝（密码不正确是最常见原因）；
 *   - 无码值且未成功  → 没有等到答复（不在范围或信号过弱）；
 *   - 两个码值均为 0 且已关联 → 被接受。
 * 原始码值一并回传：不同路由器给出的码值有差异，用于诊断。
 */
/**
 * @brief 把协议栈的接入失败码映射为契约结果档位。
 *
 * 码值取自协议栈接入状态机的 WLAN_FW_* 定义，分两类：
 * - 认证、关联或四次握手被拒：接入明确未成功，最常见原因是口令不正确；
 * - 应答超时、信标丢失、扫描未发现：没有得到对方答复，多为不在范围或信号过弱。
 */
static axk_hal_wifi_conn_result_t map_attempt_failure(uint16_t code)
{
    switch (code) {
        case WLAN_FW_AUTHENTICATION_FAIILURE:
        case WLAN_FW_AUTH_ALGO_FAIILURE:
        case WLAN_FW_ASSOCIATE_FAIILURE:
        case WLAN_FW_DEAUTH_BY_AP_WHEN_NOT_CONNECTION:
        case WLAN_FW_4WAY_HANDSHAKE_ERROR_PSK_TIMEOUT_FAILURE:
        case WLAN_FW_4WAY_HANDSHAKE_TX_DEAUTH_FRAME_TRANSMIT_FAILURE:
        case WLAN_FW_4WAY_HANDSHAKE_TX_DEAUTH_FRAME_ALLOCATE_FAIILURE:
        case WLAN_FW_4WAY_HANDSHAKE_NO_EAPOL1:
        case WLAN_FW_4WAY_HANDSHAKE_EAPOL2_SEND_FAILED:
        case WLAN_FW_4WAY_HANDSHAKE_EAPOL3_TIMEOUT:
        case WLAN_FW_4WAY_HANDSHAKE_EAPOL4_SEND_FAILED:
        case WLAN_FW_DEAUTH_IN_4WAY:
        case WLAN_FW_NETWORK_SECURITY_NOMATCH:
        case WLAN_FW_AP_STA_ENCRYPTION_TYPE_MISMATCH:
        case WLAN_FW_SAE_COMMIT_FAIL:
        case WLAN_FW_SAE_CONFIRM_FAIL:
            return AXK_HAL_WIFI_CONN_REJECTED;

        case WLAN_FW_AUTH_OR_ASSOC_RESPONSE_TIMEOUT_FAILURE:
        case WLAN_FW_AUTH_OR_ASSOC_RESPONSE_CFM_FAILURE:
        case WLAN_FW_SCAN_NO_BSSID_AND_CHANNEL:
        case WLAN_FW_BEACON_LOSS:
        case WLAN_FW_JOIN_NETWORK_FAILURE:
            return AXK_HAL_WIFI_CONN_NO_RESPONSE;

        default:
            /* 未列入的码值：不作判定，交回上层按超时兜底。
             * 不能默认按失败处理——协议栈在尝试进行中用哨兵值占位。 */
            return AXK_HAL_WIFI_CONN_UNKNOWN;
    }
}

int axk_hal_wifi_get_connect_result(const char *ssid,
                                    axk_hal_wifi_conn_result_t *result,
                                    int *status_code, int *reason_code)
{
    wifi_mgmr_connect_ind_stat_info_t info;

    if (ssid == NULL || result == NULL) {
        return -1;
    }
    *result = AXK_HAL_WIFI_CONN_UNKNOWN;
    if (status_code != NULL) {
        *status_code = -1;
    }
    if (reason_code != NULL) {
        *reason_code = -1;
    }
    if (!s_inited) {
        return -1;
    }

    /* 未关联时先看协议栈记录的失败码：接入失败不会进入连接成功指示，
     * 只有这条路径能在超时之前给出原因（口令错误约 8 s 即可判定）。
     * 发起接入时已清零，故此处任何有效码值都属于本次尝试。 */
    if (!axk_hal_wifi_sta_is_connected()) {
#if defined(CONFIG_WL80211)
        /* WL80211 把接入状态机的 WLAN_FW_* 码放在驱动全局，原始 getter 可直接读；
         * connect_ind_stat_get() 的 status/reason 字段在该适配层未填充。 */
        uint16_t st = wifi_mgmr_sta_info_status_code_get();
        uint16_t rs = wifi_mgmr_sta_info_reason_code_get();
#else
        uint16_t st = wifiMgmr.wifi_mgmr_stat_info.status_code;
        uint16_t rs = wifiMgmr.wifi_mgmr_stat_info.reason_code;
#endif

        if (st != WLAN_FW_SUCCESSFUL && st != AXK_WIFI_CODE_UNSET) {
            axk_hal_wifi_conn_result_t verdict = map_attempt_failure(st);

            if (verdict != AXK_HAL_WIFI_CONN_UNKNOWN) {
                if (status_code != NULL) {
                    *status_code = (int)st;
                }
                if (reason_code != NULL) {
                    *reason_code = (int)rs;
                }
                *result = verdict;
            }
        }
        return 0;
    }

    memset(&info, 0, sizeof(info));
#if defined(CONFIG_WL80211)
    /* 同上：is_connected 已判过，这里再挡一次，避免 SDK 状态竞态直接 assert */
    if (wl80211_glb.last_connect_params == NULL) {
        return -1;
    }
#endif
    if (wifi_mgmr_sta_connect_ind_stat_get(&info) != 0) {
        return -1;
    }
    /* 结果必须属于所查询的网络，否则视为无结果（避免读到上一次尝试的残留） */
    if (strncmp(info.ssid, ssid, sizeof(info.ssid) - 1) != 0) {
        return 0;
    }
#if defined(CONFIG_WL80211)
    {
        uint16_t st = wifi_mgmr_sta_info_status_code_get();
        uint16_t rs = wifi_mgmr_sta_info_reason_code_get();

        if (status_code != NULL) {
            *status_code = (int)st;
        }
        if (reason_code != NULL) {
            *reason_code = (int)rs;
        }
        *result = (st == 0 && rs == 0) ? AXK_HAL_WIFI_CONN_ACCEPTED
                                       : AXK_HAL_WIFI_CONN_REJECTED;
    }
#else
    if (status_code != NULL) {
        *status_code = (int)info.status_code;
    }
    if (reason_code != NULL) {
        *reason_code = (int)info.reason_code;
    }

    if (info.status_code == 0 && info.reason_code == 0) {
        *result = AXK_HAL_WIFI_CONN_ACCEPTED;
    } else {
        *result = AXK_HAL_WIFI_CONN_REJECTED;
    }
#endif
    return 0;
}

/* ======================== 临时热点（配网用） ======================== */

/**
 * 热点网段：取不常用的私有网段，避免与用户家中/热点常用网段（192.168.0/1/16.x）重叠。
 * 协议栈要求热点地址末位为 1。
 */
#define AXK_AP_IP_1  192
#define AXK_AP_IP_2  168
#define AXK_AP_IP_3  169
#define AXK_AP_IP_4  1

/* 协议栈保存的是配置中的指针，热点存活期间这些缓冲必须有效 */
static char s_ap_ssid[33];
static char s_ap_key[65];

/* 配网热点起来之前设备自身的解析服务器：收尾时若已被改成热点地址则恢复。
 * 门户 DNS 一律答自己（强制门户所需），但设备自身不该用它解析，否则会把
 * 自己的域名解析成热点地址、握手被自己的门户以 302 拒绝。 */
static ip_addr_t s_dns0_before_ap;
static bool      s_dns0_before_ap_valid;

/**
 * @brief 查询本芯片是否提供临时热点能力（HAL 契约）：本芯片支持。
 */
bool axk_hal_wifi_ap_supported(void)
{
    return true;
}

/**
 * @brief 启动热点（HAL 契约）：转接协议栈的 AP 启动接口。
 *
 * 热点地址取本文件常量（末位为 1），掩码 /24；DHCP 池交由协议栈按默认值分配。
 */
int axk_hal_wifi_ap_start(const axk_hal_wifi_ap_cfg_t *cfg)
{
    wifi_mgmr_ap_params_t params;
    ip4_addr_t ap_ip;
    ip4_addr_t ap_mask;

    if (cfg == NULL || cfg->ssid == NULL || cfg->ssid[0] == '\0') {
        return -1;
    }
    if (!s_inited) {
        return -2;
    }
    if (!wait_stack_ready()) {
        return -3;
    }
    if (s_ap_running) {
        return 0;   /* 已在运行：幂等返回 */
    }

    /* 起热点前必须等 STA 真正断开并留 2 s 收尾。
     * 热点启动时若 STA 仍在收尾，芯片会在热点信道与原网络信道之间切换，
     * 之后发送端聚合窗口会冻结（fsn 不再前进），只有冷启动能恢复。 */
    if (axk_hal_wifi_sta_is_connected()) {
        axk_hal_wifi_sta_disconnect();
    }
    for (int i = 0; i < 50 && axk_hal_wifi_sta_is_connected(); i++) {
        vTaskDelay(pdMS_TO_TICKS(100));      /* 最多等 5 s */
    }
    if (s_sta_disc_tick != 0) {
        TickType_t elapsed = xTaskGetTickCount() - s_sta_disc_tick;
        TickType_t settle = pdMS_TO_TICKS(2000);

        if (elapsed < settle) {
            vTaskDelay(settle - elapsed);
        }
    }

    strncpy(s_ap_ssid, cfg->ssid, sizeof(s_ap_ssid) - 1);
    s_ap_ssid[sizeof(s_ap_ssid) - 1] = '\0';
    s_ap_key[0] = '\0';
    if (cfg->pwd != NULL && cfg->pwd[0] != '\0') {
        strncpy(s_ap_key, cfg->pwd, sizeof(s_ap_key) - 1);
        s_ap_key[sizeof(s_ap_key) - 1] = '\0';
    }

    IP4_ADDR(&ap_ip, AXK_AP_IP_1, AXK_AP_IP_2, AXK_AP_IP_3, AXK_AP_IP_4);
    IP4_ADDR(&ap_mask, 255, 255, 255, 0);

    memset(&params, 0, sizeof(params));
    params.ssid = s_ap_ssid;
    params.key = (s_ap_key[0] != '\0') ? s_ap_key : NULL;
    params.akm = (s_ap_key[0] != '\0') ? "WPA2" : NULL;
    params.channel = cfg->channel;          /* 0：协议栈取默认信道 */
    params.use_ipcfg = true;
    params.use_dhcpd = cfg->use_dhcpd;
    params.ap_ipaddr = ap_ip.addr;
    params.ap_mask = ap_mask.addr;
    params.hidden_ssid = false;
    /* 持续发送信标（协议栈默认模式）。按需模式在无终端关联时会停发信标，
     * 终端扫描到热点后可能无法完成关联。 */
    params.bcn_mode = 2;
    /* DHCP 地址池：start 为池起始地址的末位，limit 为数量，须满足 2 ≤ start 且
     * start < start+limit-1 ≤ 254——协议栈对越界取值直接放弃启动 DHCP 服务端，
     * 表现为终端连上热点却拿不到地址。这里给出 2~11 共 10 个地址。 */
    params.start = 2;
    params.limit = 10;

    /* 热点起来之前先记下设备自身的解析服务器，收尾时按需恢复 */
    {
        const ip_addr_t *d0 = dns_getserver(0);

        if (d0 != NULL) {
            s_dns0_before_ap = *d0;
            s_dns0_before_ap_valid = true;
        }
    }

    /* 启动是异步的：wifi_mgmr_ap_start() 返回 0 只代表命令已受理，真正的结果由
     * AP_STARTED 事件给出。协议栈在 STA 断开收尾未完成时会回 CO_OP_IN_PROGRESS
     * （_ap_start_cfm:9），热点不会起来；此前只看返回值，表现为"播了请连热点但
     * 搜不到热点"。此处等事件，失败延时 300 ms 重试一次。 */
    {
        int attempt;
        int i;

        for (attempt = 0; attempt < 3; attempt++) {
            s_ap_started = false;
            if (wifi_mgmr_ap_start(&params) == 0) {
                for (i = 0; i < 20 && !s_ap_started; i++) {
                    vTaskDelay(pdMS_TO_TICKS(50));   /* 最多等 1 s */
                }
                if (s_ap_started) {
                    break;
                }
            }
            printf("[WIFI] ap start attempt %d failed\r\n", attempt + 1);
            vTaskDelay(pdMS_TO_TICKS(300));
        }
        if (!s_ap_started) {
            return -4;
        }
    }
    /* 每次热点启动都从零计数：协议栈停止热点时不会为仍关联的终端逐个补发离开事件，
     * 计数会残留，导致下一次热点期间误判"始终有终端"，从而一直不做扫描。 */
    s_ap_sta_count = 0;
    s_ap_running = true;
    ap_publish_dns();
    /* 终端的 DNS（热点地址）已按网卡下发；这里把设备自身的解析服务器恢复为
     * 热点起来之前的值。协议栈在热点启动时会把全局解析器改成热点地址，
     * 设备用它解析会把自己的域名解析到热点上，配网成功后的云端建联随即
     * 被自己的门户接走。终端仍从 DHCP 选项拿到热点地址，强制门户不受影响。 */
    {
        const ip_addr_t *cur = dns_getserver(0);
        ip_addr_t ap_ip;

        IP4_ADDR(&ap_ip, AXK_AP_IP_1, AXK_AP_IP_2, AXK_AP_IP_3, AXK_AP_IP_4);
        if (s_dns0_before_ap_valid && cur != NULL && !ip_addr_isany(cur) &&
            ip_addr_cmp(cur, &ap_ip)) {
            dns_setserver(0, &s_dns0_before_ap);
            printf("[WEBPROV] dns0 was the ap address, restored to %s\r\n",
                   ipaddr_ntoa(&s_dns0_before_ap));
        }
    }
    return 0;
}

/**
 * @brief 把热点自身地址作为 DNS 下发给连上来的终端。
 *
 * 终端的联网探测（安卓的 generate_204、iOS 的 hotspot-detect 等）必须先解析域名，
 * 才会发出那次能触发「强制门户」提示的 HTTP 请求；不下发可用 DNS 时终端拿不到解析
 * 结果，系统只会判定「无法上网」，配网页也就不会自动弹出——用户必须自己输入地址。
 */
static void ap_publish_dns(void)
{
    ip_addr_t dns;
    struct netif *n;

    IP4_ADDR(ip_2_ip4(&dns), AXK_AP_IP_1, AXK_AP_IP_2, AXK_AP_IP_3, AXK_AP_IP_4);
    /* 协议栈打包 DNS 选项时无条件走了"外部配置了固定 DNS"分支（该分支的兜底值
     * 恰为 0.0.0.0），"未配置则用网关地址"的分支从未生效，终端只拿到 0.0.0.0。
     * 协议栈补丁 0002 已修正该条件编译并把 DNS 槽位数由 0 改为 1；此处按网关地址
     * 显式指定，使下发值不依赖打包侧的兜底。逐张网卡尝试：该接口对没有 DHCP 服务
     * 的网卡直接返回错误，重复添加同一地址会被忽略（同址写入同一槽位），
     * 因此无需依赖 VIF 到网卡的映射。 */
    for (n = netif_list; n != NULL; n = n->next) {
        (void)dhcpd_add_dns_server(n, &dns);
    }
}

/* 站号 idx 是否是一个真实关联的终端：站号回填一致 + is_used + AID 非 0。
 * 越界站号会返回"成功"并带出垃圾数据，缺了这道过滤会对不存在的站号发删除调用。 */
#if !defined(CONFIG_WL80211)
static bool axk_hal_ap_sta_valid(const struct wifi_sta_basic_info *info, int idx)
{
    return (info->is_used != 0) && ((int)info->sta_idx == idx) && (info->aid != 0);
}
#endif

/**
 * @brief 停止热点（HAL 契约）。
 */
int axk_hal_wifi_ap_stop(void)
{
    int ret;

    if (!s_ap_running) {
        return 0;   /* 未运行：幂等返回 */
    }

    /* 停热点前逐个"点名断开"已连终端：协议栈停 AP 时发的是广播去认证帧，很多手机/网卡的
     * 驱动会忽略广播帧，只能等信标丢失超时（数秒）才判掉线——表现为"设备已经退出配网、
     * 页面却还活着"。点名（单播）让终端立刻掉线，页面随即失效。 */
#if defined(CONFIG_WL80211)
    {
        int i;

        /* WL80211 没有 wifi_mgmr_ap_sta_info_get；直接遍历驱动的 AID 表
         * （最多 4 个并发终端，配网场景足够），逐个单播去认证。 */
        for (i = 0; i < (int)(sizeof(wl80211_glb.aid_list) / sizeof(wl80211_glb.aid_list[0])); i++) {
            if (wl80211_glb.aid_list[i].used) {
                int dret = wifi_mgmr_ap_sta_delete(wl80211_glb.aid_list[i].sta_idx);

                printf("[WIFI] deauth client %02x:%02x:%02x:%02x:%02x:%02x: %s\r\n",
                       wl80211_glb.aid_list[i].mac[0], wl80211_glb.aid_list[i].mac[1],
                       wl80211_glb.aid_list[i].mac[2], wl80211_glb.aid_list[i].mac[3],
                       wl80211_glb.aid_list[i].mac[4], wl80211_glb.aid_list[i].mac[5],
                       (dret == 0) ? "ok" : "failed");
            }
        }
    }
#else
    {
        struct wifi_sta_basic_info info;
        int idx;

        for (idx = 0; idx < 16; idx++) {
            memset(&info, 0, sizeof(info));
            if (wifi_mgmr_ap_sta_info_get(&info, (uint8_t)idx) == 0 &&
                axk_hal_ap_sta_valid(&info, idx)) {
                int dret = wifi_mgmr_ap_sta_delete((uint8_t)idx);

                printf("[WIFI] deauth client %02x:%02x:%02x:%02x:%02x:%02x: %s\r\n",
                       info.sta_mac[0], info.sta_mac[1], info.sta_mac[2],
                       info.sta_mac[3], info.sta_mac[4], info.sta_mac[5],
                       (dret == 0) ? "ok" : "failed");
            }
        }
    }
#endif

    ret = wifi_mgmr_ap_stop();
    if (ret != 0) {
        /* 失败原因必须留痕：协议栈的停 AP 存在静默早退路径，命中时热点会留在空口上 */
        printf("[WIFI] ap stop failed: ret=%d\r\n", ret);
        return -1;
    }
    s_ap_sta_count = 0;
    s_ap_running = false;
    s_ap_stop_tick = xTaskGetTickCount();

    /* 若设备自身的解析服务器在配网期间被改成了热点地址，恢复为热点起来之前的值：
     * 门户 DNS 一律答自己（强制门户所需），但设备自身用它解析就会把自己的域名
     * 解析到热点地址上，出站连接随即被自己的门户接走。只在“确实是热点地址”
     * 时才恢复，避免覆盖运营商/路由器在这次联网中新下发的 DNS。 */
    {
        const ip_addr_t *cur = dns_getserver(0);
        ip_addr_t ap_ip;

        IP4_ADDR(&ap_ip, AXK_AP_IP_1, AXK_AP_IP_2, AXK_AP_IP_3, AXK_AP_IP_4);
        if (s_dns0_before_ap_valid && cur != NULL && !ip_addr_isany(cur) &&
            ip_addr_cmp(cur, &ap_ip)) {
            dns_setserver(0, &s_dns0_before_ap);
            printf("[WEBPROV] dns0 was the ap address, restored to %s\r\n",
                   ipaddr_ntoa(&s_dns0_before_ap));
        }
    }
    return 0;
}

/**
 * @brief 查询热点 IPv4 地址（HAL 契约）：返回本文件设定的热点地址。
 */
int axk_hal_wifi_ap_get_ip(char *ip_str, size_t len)
{
    if (ip_str == NULL || len < 16) {
        return -1;
    }
    if (!s_ap_running) {
        return -2;
    }
    snprintf(ip_str, len, "%d.%d.%d.%d",
             AXK_AP_IP_1, AXK_AP_IP_2, AXK_AP_IP_3, AXK_AP_IP_4);
    return 0;
}

bool axk_hal_wifi_ap_has_sta(void)
{
    /* 计数由协议栈的终端加入/离开事件维护。若终端异常消失而未上报离开事件，
     * 计数会偏高：后果仅是该轮不做扫描（列表用缓存），不会造成误判连接结果。 */
    return (s_ap_sta_count > 0);
}
