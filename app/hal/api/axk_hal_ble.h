/**
 * @file      axk_hal_ble.h
 * @brief     应用层 HAL —— BLE 接口契约
 * @author    Master-Yang
 * @date      2026-08-20
 * @version   1.0.0
 *
 * 设计原则：
 * - 通用机制而非协议特化：本接口提供"广播 / GATT 服务注册 / 通知 / 事件"等
 *   通用能力；BLUFI 等具体协议的服务表与回调由调用方（app/provisioning）定义。
 * - 协议知识归 app，机制归芯片：广播数据（AD 字节流）由调用方拼装，
 *   hal 只负责按参数发送。
 * - 连接标识使用不透明整数 conn_id，app 不得接触平台连接句柄。
 * - 连接状态权威值由 app 层从事件维护（BLE server 上电必然未连接，
 *   事件可靠，无启动同步场景），本层不提供状态查询。
 * - 返回值约定：0 = 成功，负值 = 错误码。
 * - 事件回调与 write_cb 运行在 BLE 栈上下文，回调内禁止阻塞。
 */

#ifndef AXK_HAL_BLE_H
#define AXK_HAL_BLE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* 广播数据最大长度（BLE 规范 31 字节） */
#define AXK_HAL_BLE_ADV_DATA_MAX_LEN 31

/* 特征属性位（与芯片 SDK BT_GATT_CHRC_* 语义对齐，勿改） */
#define AXK_HAL_BLE_CHRC_READ      0x02
#define AXK_HAL_BLE_CHRC_WRITE     0x08
#define AXK_HAL_BLE_CHRC_NOTIFY    0x10
#define AXK_HAL_BLE_CHRC_INDICATE  0x20

/* 特征访问权限位 */
#define AXK_HAL_BLE_PERM_READ      0x01
#define AXK_HAL_BLE_PERM_WRITE     0x02

/* BLE 事件类型 */
typedef enum {
    AXK_HAL_BLE_EVT_CONNECTED,     /* 对端连入 */
    AXK_HAL_BLE_EVT_DISCONNECTED,  /* 与对端断开 */
    AXK_HAL_BLE_EVT_MTU_UPDATED,   /* MTU 协商完成 */
} axk_hal_ble_evt_t;

/* 事件载荷 */
typedef struct {
    axk_hal_ble_evt_t evt;     /* 事件类型 */
    int      conn_id;          /* 平台无关连接标识（-1 = 无效） */
    int      reason;           /* DISCONNECTED 时有效：平台原因码 */
    uint16_t mtu;              /* MTU_UPDATED 时有效 */
    uint8_t  peer_addr[6];     /* 对端 MAC */
} axk_hal_ble_evt_info_t;

/* 事件回调：由实现方在 BLE 栈上下文调用，回调内禁止阻塞 */
typedef void (*axk_hal_ble_evt_cb_t)(const axk_hal_ble_evt_info_t *info,
                                     void *arg);

/* 广播参数 */
typedef struct {
    uint16_t adv_int_min;   /* 广播间隔最小值（0.625ms 单位） */
    uint16_t adv_int_max;   /* 广播间隔最大值（0.625ms 单位） */
    uint8_t  channel_map;   /* 信道位图：bit0=37 bit1=38 bit2=39 */
} axk_hal_ble_adv_param_t;

/* 广播数据：adv data 与 scan response，由调用方按 BLE 规范拼装 */
typedef struct {
    uint8_t data[AXK_HAL_BLE_ADV_DATA_MAX_LEN]; /* adv data */
    uint8_t data_len;                            /* adv data 长度 */
    uint8_t rsp[AXK_HAL_BLE_ADV_DATA_MAX_LEN];   /* scan response */
    uint8_t rsp_len;                             /* scan response 长度 */
} axk_hal_ble_adv_data_t;

/* GATT 特征（由协议模块定义，hal 注册） */
typedef struct {
    uint16_t uuid;   /* 16-bit 特征 UUID */
    uint8_t  props;  /* AXK_HAL_BLE_CHRC_* 位组合 */
    uint8_t  perms;  /* AXK_HAL_BLE_PERM_* 位组合 */
    /* 对端写入回调：运行在 BLE 栈上下文，禁止阻塞；
     * 返回 0 表示已处理，负值表示处理失败 */
    int (*write_cb)(int conn_id, const uint8_t *data, uint16_t len,
                    void *arg);
    void *arg;       /* write_cb 上下文参数 */
} axk_hal_ble_char_t;

/* GATT 服务（由协议模块定义，hal 注册） */
typedef struct {
    uint16_t uuid;                    /* 16-bit 服务 UUID */
    const axk_hal_ble_char_t *chars;  /* 特征表（不可为 NULL） */
    uint8_t  char_count;              /* 特征数量 */
} axk_hal_ble_svc_t;

/**
 * @brief  初始化 BLE 子系统（server 角色）并注册事件回调。
 * @param[in]  cb  事件回调（不可为 NULL）
 * @param[in]  arg 回调上下文参数
 * @return  0 成功；负值错误码
 */
int axk_hal_ble_init(axk_hal_ble_evt_cb_t cb, void *arg);

/**
 * @brief  反初始化 BLE 子系统（关闭栈）。
 * @return  0 成功；负值错误码
 */
int axk_hal_ble_deinit(void);

/**
 * @brief  按参数启动广播。
 * @param[in]  param 广播参数（不可为 NULL）
 * @param[in]  data  广播数据（不可为 NULL）
 * @return  0 成功；负值错误码
 */
int axk_hal_ble_adv_start(const axk_hal_ble_adv_param_t *param,
                          const axk_hal_ble_adv_data_t *data);

/**
 * @brief  停止广播。
 * @return  0 成功；负值错误码
 */
int axk_hal_ble_adv_stop(void);

/**
 * @brief  注册一个 GATT 服务（可多次调用注册多个服务）。
 * @param[in]  svc 服务表（不可为 NULL）
 * @return  0 成功；负值错误码
 */
int axk_hal_ble_gatt_register(const axk_hal_ble_svc_t *svc);

/**
 * @brief  注销已注册的 GATT 服务。
 * @return  0 成功；负值错误码
 */
int axk_hal_ble_gatt_unregister(void);

/**
 * @brief  向指定连接的通知特征发送数据（下行）。
 * @param[in]  conn_id   连接标识
 * @param[in]  char_uuid 特征 UUID（须已在注册的服务表中）
 * @param[in]  data      数据（不可为 NULL）
 * @param[in]  len       数据长度
 * @return  0 成功；负值错误码
 */
int axk_hal_ble_notify_send(int conn_id, uint16_t char_uuid,
                            const uint8_t *data, uint16_t len);

/**
 * @brief  断开指定连接。
 * @param[in]  conn_id 连接标识
 * @return  0 成功；负值错误码
 */
int axk_hal_ble_disconnect(int conn_id);

/**
 * @brief  断开所有连接。
 * @return  0 成功；负值错误码
 */
int axk_hal_ble_disconnect_all(void);

/**
 * @brief  获取本机 BLE MAC 地址。
 * @param[out]  mac  6 字节 MAC（不可为 NULL）
 * @return  0 成功；负值错误码
 */
int axk_hal_ble_get_mac(uint8_t mac[6]);

#endif /* AXK_HAL_BLE_H */
