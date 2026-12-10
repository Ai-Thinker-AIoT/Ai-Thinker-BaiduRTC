/**
 * @file      axk_hal_ble_bl616cl.c
 * @brief     BL616CL BLE HAL 实现（配网用 server 角色）
 * @author    Master-Yang
 * @date      2026-09-15
 * @version   1.0.0
 *
 * 实现 app/hal/api/axk_hal_ble.h 契约：
 * - 通用 GATT 服务表注册：调用方（配网模块）传入服务表，本层构建为
 *   blestack 的 bt_gatt_attr 数组并注册；
 * - 连接以不透明 conn_id 标识，本层维护 id ↔ bt_conn 注册表；
 * - 事件（CONNECTED/DISCONNECTED/MTU_UPDATED）从 blestack 回调翻译发布；
 * - 广播数据由调用方按 BLE 规范拼装，本层只按参数透传。
 *
 * 控制器差异：
 * - 控制器启动入口为 btble_controller_init()，关闭时需追加
 *   btble_controller_deinit()；
 * - 协议栈未启动时读取本机地址使用控制器侧的 btblecontroller_efuse_read_mac()，
 *   与控制器加载广播地址的数据源一致。
 *
 * 运行期约束：本层不初始化 PHY/RF 参数，无线初始化须由调用方先行完成
 * （由 WiFi HAL 的 axk_hal_wifi_init() 完成）。
 */

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include <FreeRTOS.h>
#include <task.h>

#include <bluetooth.h>
#include <conn.h>
#include <conn_internal.h>
#include <hci_driver.h>
#include <hci_core.h>
#include <gatt.h>
#include <btble_lib_api.h>
#include <btblecontroller_port.h>
#include <bl616cl_mfg_media.h>

#include "axk_hal_ble.h"

/* 连接注册表上限（产品实际单连接，留余量） */
#define AXK_HAL_BLE_CONN_MAX 4

/* 控制器加载本机地址的入口（协议栈中为弱符号）：基地址取模组出厂 MAC，
 * 蓝牙公共地址使用基地址 +1，与产品固件的地址约定保持一致。 */
int btblecontroller_efuse_read_mac(uint8_t mac[6])
{
    if (mac == NULL) {
        return -1;
    }
    if (mfg_media_read_macaddr_with_lock(mac, 1) != 0) {
        return -2;
    }
    mac[5] += 1;
    return 0;
}

/* GATT 服务表上限：特征数 + 每特征最多 3 项 attr（声明/值/CCC） */
#define AXK_HAL_BLE_MAX_CHARS 4
#define AXK_HAL_BLE_MAX_ATTRS (1 + AXK_HAL_BLE_MAX_CHARS * 3)

/* 断开等待：轮询次数与间隔 */
#define AXK_HAL_BLE_DEINIT_WAIT_LOOP   10
#define AXK_HAL_BLE_DEINIT_WAIT_MS     500
#define AXK_HAL_BLE_DISC_ALL_WAIT_LOOP 15
#define AXK_HAL_BLE_DISC_ALL_WAIT_MS   100
#define AXK_HAL_BLE_DISC_ALL_DRAIN_MS  300

/* 事件回调 */
static axk_hal_ble_evt_cb_t s_evt_cb = NULL;
static void *s_evt_arg = NULL;

/* 连接注册表 */
static struct bt_conn *s_conn_tbl[AXK_HAL_BLE_CONN_MAX];

/* GATT 构建缓冲 */
static struct bt_gatt_attr s_gatt_attrs[AXK_HAL_BLE_MAX_ATTRS];
static struct bt_uuid_16 s_svc_uuid16;
static struct bt_uuid_16 s_char_uuid16[AXK_HAL_BLE_MAX_CHARS];
/* 标准 GATT UUID：SDK 的 BT_UUID_GATT_* 宏展开为栈上复合字面量，
 * 仅在静态初始化场景下有效，运行时赋值会得到悬空指针，这里改用
 * 本文件持有的静态实例。 */
static struct bt_uuid_16 s_primary_uuid16 = BT_UUID_INIT_16(0x2800);
static struct bt_uuid_16 s_chrc_uuid16 = BT_UUID_INIT_16(0x2803);
static struct bt_uuid_16 s_ccc_uuid16 = BT_UUID_INIT_16(0x2902);
static struct bt_gatt_chrc s_gatt_chrcs[AXK_HAL_BLE_MAX_CHARS];
static struct _bt_gatt_ccc s_gatt_cccs[AXK_HAL_BLE_MAX_CHARS];
static struct bt_gatt_service s_gatt_svc;
static axk_hal_ble_char_t s_reg_chars[AXK_HAL_BLE_MAX_CHARS];
static const struct bt_gatt_attr *s_char_value_attrs[AXK_HAL_BLE_MAX_CHARS];
static uint8_t s_reg_char_count = 0;
static bool s_gatt_registered = false;

/**
 * @brief 反转字节数组顺序（MAC 地址端序转换）。
 */
static void reverse_bytes(uint8_t *arr, uint32_t size)
{
    uint8_t tmp;
    uint32_t i;

    for (i = 0; i < size / 2; i++) {
        tmp = arr[i];
        arr[i] = arr[size - 1 - i];
        arr[size - 1 - i] = tmp;
    }
}

/**
 * @brief 发布事件。
 */
static void ble_publish(const axk_hal_ble_evt_info_t *info)
{
    if (s_evt_cb != NULL) {
        s_evt_cb(info, s_evt_arg);
    }
}

static int conn_lookup_id(struct bt_conn *conn);

/**
 * @brief 为连接分配 conn_id（返回槽位下标，-1 表满）。
 */
static int conn_assign_id(struct bt_conn *conn)
{
    int i;

    /* 同一连接重复上报时复用已有 id，避免同一连接占用多个槽位 */
    i = conn_lookup_id(conn);
    if (i >= 0) {
        return i;
    }

    for (i = 0; i < AXK_HAL_BLE_CONN_MAX; i++) {
        if (s_conn_tbl[i] == NULL) {
            s_conn_tbl[i] = conn;
            return i;
        }
    }
    return -1;
}

/**
 * @brief 按连接指针查找 conn_id。
 */
static int conn_lookup_id(struct bt_conn *conn)
{
    int i;

    for (i = 0; i < AXK_HAL_BLE_CONN_MAX; i++) {
        if (s_conn_tbl[i] == conn) {
            return i;
        }
    }
    return -1;
}

/**
 * @brief 释放连接槽位。
 */
static void conn_release(struct bt_conn *conn)
{
    int i;

    for (i = 0; i < AXK_HAL_BLE_CONN_MAX; i++) {
        if (s_conn_tbl[i] == conn) {
            s_conn_tbl[i] = NULL;
            return;
        }
    }
}

/**
 * @brief 按 conn_id 查找连接。
 */
static struct bt_conn *conn_lookup(int conn_id)
{
    if (conn_id < 0 || conn_id >= AXK_HAL_BLE_CONN_MAX) {
        return NULL;
    }
    return s_conn_tbl[conn_id];
}

/**
 * @brief GATT 值属性写入回调：按 attr 定位特征并调用其 write_cb。
 */
static ssize_t gatt_write_cb(struct bt_conn *conn,
                             const struct bt_gatt_attr *attr,
                             const void *buf, u16_t len,
                             u16_t offset, u8_t flags)
{
    int i;
    int conn_id;

    (void)offset;
    (void)flags;
    conn_id = conn_lookup_id(conn);
    for (i = 0; i < s_reg_char_count; i++) {
        if (attr == s_char_value_attrs[i]) {
            if (s_reg_chars[i].write_cb != NULL) {
                s_reg_chars[i].write_cb(conn_id, (const uint8_t *)buf, len,
                                        s_reg_chars[i].arg);
            }
            break;
        }
    }
    return len;
}

/**
 * @brief CCC 订阅变化回调（仅记录）。
 */
static void gatt_ccc_changed(const struct bt_gatt_attr *attr, u16_t value)
{
    (void)attr;
    (void)value;
}

/**
 * @brief 连接建立回调：分配 conn_id 并发布 CONNECTED。
 */
static void ble_connected(struct bt_conn *conn, u8_t err)
{
    axk_hal_ble_evt_info_t info;
    const bt_addr_le_t *addr;
    int conn_id;

    (void)err;
    if (conn->type != BT_CONN_TYPE_LE) {
        return;
    }
    conn_id = conn_assign_id(conn);
    if (conn_id < 0) {
        return;
    }

    memset(&info, 0, sizeof(info));
    info.evt = AXK_HAL_BLE_EVT_CONNECTED;
    info.conn_id = conn_id;
    addr = bt_conn_get_dst(conn);
    if (addr != NULL) {
        memcpy(info.peer_addr, addr->a.val, 6);
        reverse_bytes(info.peer_addr, 6);
    }
    ble_publish(&info);
}

/**
 * @brief 连接断开回调：释放 conn_id 并发布 DISCONNECTED。
 */
static void ble_disconnected(struct bt_conn *conn, u8_t reason)
{
    axk_hal_ble_evt_info_t info;
    int conn_id;

    if (conn->type != BT_CONN_TYPE_LE) {
        return;
    }
    conn_id = conn_lookup_id(conn);
    conn_release(conn);

    memset(&info, 0, sizeof(info));
    info.evt = AXK_HAL_BLE_EVT_DISCONNECTED;
    info.conn_id = conn_id;
    info.reason = (int)reason;
    ble_publish(&info);
}

/**
 * @brief 连接参数请求：接受。
 */
static bool ble_le_param_req(struct bt_conn *conn,
                             struct bt_le_conn_param *param)
{
    (void)conn;
    (void)param;
    return true;
}

/**
 * @brief 连接参数更新：仅记录。
 */
static void ble_le_param_updated(struct bt_conn *conn, u16_t interval,
                                 u16_t latency, u16_t timeout)
{
    (void)conn;
    (void)interval;
    (void)latency;
    (void)timeout;
}

/**
 * @brief PHY 更新：仅记录。
 */
static void ble_le_phy_updated(struct bt_conn *conn, u8_t tx_phy,
                               u8_t rx_phy)
{
    (void)conn;
    (void)tx_phy;
    (void)rx_phy;
}

/**
 * @brief MTU 协商完成：发布 MTU_UPDATED。
 */
static void ble_mtu_changed(struct bt_conn *conn, int mtu)
{
    axk_hal_ble_evt_info_t info;
    int conn_id;

    conn_id = conn_lookup_id(conn);
    memset(&info, 0, sizeof(info));
    info.evt = AXK_HAL_BLE_EVT_MTU_UPDATED;
    info.conn_id = conn_id;
    info.mtu = (uint16_t)mtu;
    ble_publish(&info);
}

/**
 * @brief BLE 栈使能结果回调。
 */
static void ble_enable_cb(int err)
{
    (void)err;
}

/**
 * @brief 遍历断开回调。
 */
static void ble_disconnect_all_cb(struct bt_conn *conn, void *data)
{
    (void)data;
    if (conn->state == BT_CONN_CONNECTED) {
        bt_conn_disconnect(conn, BT_HCI_ERR_REMOTE_USER_TERM_CONN);
    }
}

/* 连接回调表 */
static struct bt_conn_cb s_conn_callbacks = {
    .connected = ble_connected,
    .disconnected = ble_disconnected,
    .le_param_req = ble_le_param_req,
    .le_param_updated = ble_le_param_updated,
    .le_phy_updated = ble_le_phy_updated,
};

/**
 * @brief 初始化 BLE 子系统（HAL 契约）。
 */
int axk_hal_ble_init(axk_hal_ble_evt_cb_t cb, void *arg)
{
    if (cb == NULL) {
        return -1;
    }
    s_evt_cb = cb;
    s_evt_arg = arg;
    memset(s_conn_tbl, 0, sizeof(s_conn_tbl));

    btble_controller_init(configMAX_PRIORITIES - 1);
    hci_driver_init();
    bt_enable(ble_enable_cb);
    bt_gatt_register_mtu_callback(ble_mtu_changed);
    /* 连接回调每次初始化都必须注册：协议栈关闭时会清空回调链，而配网收尾
     * 会关闭协议栈；只在首次注册会使后续配网会话收不到连接与断开事件，
     * 连接表为空导致下行数据无法发出。注册接口对同一结构体重复注册会
     * 直接返回，可跨初始化周期重复调用。 */
    bt_conn_cb_register(&s_conn_callbacks);
    return 0;
}

/**
 * @brief 反初始化 BLE 子系统（HAL 契约）。
 *
 * 控制器由 bt_disable() 内部一并关闭（协议栈 bt_disable_action() 已调用
 * 控制器反初始化），此处不得再调用一次：重复反初始化会卡住，
 * 使配网收尾无法完成，后续配网也就不再广播。
 */
int axk_hal_ble_deinit(void)
{
    int i;

    bt_conn_foreach(BT_CONN_TYPE_ALL, ble_disconnect_all_cb, NULL);
    for (i = 0; i < AXK_HAL_BLE_DEINIT_WAIT_LOOP; i++) {
        if (!le_check_valid_conn()) {
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(AXK_HAL_BLE_DEINIT_WAIT_MS));
    }
    bt_le_adv_stop();
    bt_disable();
    s_evt_cb = NULL;
    return 0;
}

/**
 * @brief 启动广播（HAL 契约）。
 *
 * 当前固定可连接广播（使用名称、单次），与配网场景一致。
 */
int axk_hal_ble_adv_start(const axk_hal_ble_adv_param_t *param,
                          const axk_hal_ble_adv_data_t *data)
{
    struct bt_le_adv_param adv_param;

    if (param == NULL || data == NULL) {
        return -1;
    }
    memset(&adv_param, 0, sizeof(adv_param));
    adv_param.id = 0;
    adv_param.interval_min = param->adv_int_min;
    adv_param.interval_max = param->adv_int_max;
    adv_param.options = BT_LE_ADV_OPT_CONNECTABLE |
                        BT_LE_ADV_OPT_USE_NAME |
                        BT_LE_ADV_OPT_ONE_TIME;

    set_adv_param(&adv_param);
    set_ad_and_rsp_d(BT_HCI_OP_LE_SET_ADV_DATA,
                     (u8_t *)data->data, data->data_len);
    set_ad_and_rsp_d(BT_HCI_OP_LE_SET_SCAN_RSP_DATA,
                     (u8_t *)data->rsp, data->rsp_len);
    return set_adv_enable(1);
}

/**
 * @brief 停止广播（HAL 契约）。
 */
int axk_hal_ble_adv_stop(void)
{
    bt_le_adv_stop();
    return 0;
}

/**
 * @brief 注册 GATT 服务（HAL 契约）。
 */
int axk_hal_ble_gatt_register(const axk_hal_ble_svc_t *svc)
{
    int n = 0;
    int i;

    if (svc == NULL || svc->chars == NULL || svc->char_count == 0 ||
        svc->char_count > AXK_HAL_BLE_MAX_CHARS || s_gatt_registered) {
        return -1;
    }

    memset(s_gatt_attrs, 0, sizeof(s_gatt_attrs));
    memset(s_char_uuid16, 0, sizeof(s_char_uuid16));
    memset(s_gatt_chrcs, 0, sizeof(s_gatt_chrcs));
    memset(s_gatt_cccs, 0, sizeof(s_gatt_cccs));
    memcpy(s_reg_chars, svc->chars,
           sizeof(axk_hal_ble_char_t) * svc->char_count);
    s_reg_char_count = svc->char_count;

    /* 主服务声明 */
    s_svc_uuid16.uuid.type = BT_UUID_TYPE_16;
    s_svc_uuid16.val = svc->uuid;
    s_gatt_attrs[n].uuid = (const struct bt_uuid *)&s_primary_uuid16;
    s_gatt_attrs[n].perm = BT_GATT_PERM_READ;
    s_gatt_attrs[n].read = bt_gatt_attr_read_service;
    s_gatt_attrs[n].write = NULL;
    s_gatt_attrs[n].user_data = &s_svc_uuid16;
    n++;

    /* 逐特征构建：声明 attr + 值 attr（+ CCC attr） */
    for (i = 0; i < svc->char_count; i++) {
        s_char_uuid16[i].uuid.type = BT_UUID_TYPE_16;
        s_char_uuid16[i].val = svc->chars[i].uuid;
        s_gatt_chrcs[i].uuid = (struct bt_uuid *)&s_char_uuid16[i];
        s_gatt_chrcs[i].value_handle = 0;
        s_gatt_chrcs[i].properties = svc->chars[i].props;
        s_gatt_cccs[i].cfg_changed = gatt_ccc_changed;

        s_gatt_attrs[n].uuid = (const struct bt_uuid *)&s_chrc_uuid16;
        s_gatt_attrs[n].perm = BT_GATT_PERM_READ;
        s_gatt_attrs[n].read = bt_gatt_attr_read_chrc;
        s_gatt_attrs[n].write = NULL;
        s_gatt_attrs[n].user_data = &s_gatt_chrcs[i];
        n++;

        s_gatt_attrs[n].uuid = (const struct bt_uuid *)&s_char_uuid16[i];
        s_gatt_attrs[n].perm = svc->chars[i].perms;
        s_gatt_attrs[n].read = NULL;
        s_gatt_attrs[n].write =
            (svc->chars[i].props & AXK_HAL_BLE_CHRC_WRITE)
                ? gatt_write_cb : NULL;
        s_gatt_attrs[n].user_data = NULL;
        s_char_value_attrs[i] = &s_gatt_attrs[n];
        n++;

        if (svc->chars[i].props &
            (AXK_HAL_BLE_CHRC_NOTIFY | AXK_HAL_BLE_CHRC_INDICATE)) {
            s_gatt_attrs[n].uuid = (const struct bt_uuid *)&s_ccc_uuid16;
            s_gatt_attrs[n].perm = BT_GATT_PERM_READ | BT_GATT_PERM_WRITE;
            s_gatt_attrs[n].read = bt_gatt_attr_read_ccc;
            s_gatt_attrs[n].write = bt_gatt_attr_write_ccc;
            s_gatt_attrs[n].user_data = &s_gatt_cccs[i];
            n++;
        }
    }

    s_gatt_svc.attrs = s_gatt_attrs;
    s_gatt_svc.attr_count = (size_t)n;
    if (bt_gatt_service_register(&s_gatt_svc) != 0) {
        return -1;
    }
    s_gatt_registered = true;
    return 0;
}

/**
 * @brief 注销 GATT 服务（HAL 契约）。
 */
int axk_hal_ble_gatt_unregister(void)
{
    if (s_gatt_registered) {
        bt_gatt_service_unregister(&s_gatt_svc);
        s_gatt_registered = false;
    }
    return 0;
}

/**
 * @brief 向指定连接的通知特征发送数据（HAL 契约）。
 */
int axk_hal_ble_notify_send(int conn_id, uint16_t char_uuid,
                            const uint8_t *data, uint16_t len)
{
    struct bt_conn *conn;
    const struct bt_gatt_attr *value_attr = NULL;
    int i;

    conn = conn_lookup(conn_id);
    if (conn == NULL || data == NULL) {
        return -1;
    }
    for (i = 0; i < s_reg_char_count; i++) {
        if (s_reg_chars[i].uuid == char_uuid) {
            value_attr = s_char_value_attrs[i];
            break;
        }
    }
    if (value_attr == NULL) {
        return -1;
    }
    return bt_gatt_notify(conn, value_attr, (void *)data, len);
}

/**
 * @brief 断开指定连接（HAL 契约）。
 */
int axk_hal_ble_disconnect(int conn_id)
{
    struct bt_conn *conn = conn_lookup(conn_id);

    if (conn == NULL) {
        return -1;
    }
    return bt_conn_disconnect(conn, BT_HCI_ERR_REMOTE_USER_TERM_CONN);
}

/**
 * @brief 断开所有连接并等待完成（HAL 契约）。
 */
int axk_hal_ble_disconnect_all(void)
{
    bool had_conn = false;
    int i;

    bt_conn_foreach(BT_CONN_TYPE_ALL, ble_disconnect_all_cb, NULL);
    for (i = 0; i < AXK_HAL_BLE_DISC_ALL_WAIT_LOOP; i++) {
        if (!le_check_valid_conn()) {
            break;
        }
        had_conn = true;
        vTaskDelay(pdMS_TO_TICKS(AXK_HAL_BLE_DISC_ALL_WAIT_MS));
    }
    /* 曾存在连接时额外等待连接清理工作排空 */
    if (had_conn) {
        vTaskDelay(pdMS_TO_TICKS(AXK_HAL_BLE_DISC_ALL_DRAIN_MS));
    }
    return 0;
}

/**
 * @brief 获取本机 BLE MAC（HAL 契约）。
 *
 * 返回顺序与既有产品固件一致：数组下标 0 为 MAC 最高字节（串口横幅按此顺序打印）。
 */
int axk_hal_ble_get_mac(uint8_t mac[6])
{
    bt_addr_le_t addr;

    if (mac == NULL) {
        return -1;
    }
    /* 协议栈已初始化：取控制器设置的公共地址（栈内为低字节在前） */
    if (s_evt_cb != NULL) {
        memset(&addr, 0, sizeof(addr));
        bt_get_local_public_address(&addr);
        memcpy(mac, addr.a.val, 6);
        reverse_bytes(mac, 6);
        return 0;
    }
    /* 协议栈未初始化（开机横幅等场景）：经控制器端口读取本机地址，
     * 与控制器加载广播地址使用同一数据源，不做地址偏移。 */
    if (btblecontroller_efuse_read_mac(mac) != 0) {
        return -1;
    }
    return 0;
}
