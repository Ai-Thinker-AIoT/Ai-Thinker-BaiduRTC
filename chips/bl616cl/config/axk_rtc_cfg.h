/**
 * @file      axk_rtc_cfg.h
 * @brief     BL616CL 参考配置：产品参数（版本 / OTA / 产品标识）
 * @author    Master-Yang
 * @date      2026-09-15
 * @version   1.0.0
 *
 * 固件版本信息与 OTA 服务器配置集中于此。FW_VERSION 是固件版本的唯一来源：
 * 发布新版本时修改这里并提交，构建只读取本值，不再接受命令行覆盖。
 * OTA 测试脚本需要比当前版本更高的测试包时，用显式的 AXK_OTA_TEST 开关，
 * 构建日志会标注 TEST BUILD。
 */

#ifndef AXK_RTC_CFG_H
#define AXK_RTC_CFG_H

#define FW_VERSION "1.2"
#define HW_VERSION "BL616CL_BD_V1.0"

/* 开机横幅 board 行显示的产品标识 */
#define AXK_BOARD_NAME "AiPi-PalChatV3-BD"

/* 开机横幅 arch 行显示的芯片架构标识 */
#define AXK_ARCH_NAME  "BL616CL"

#ifdef ASR_LANGUAGE_ENGISH
#define PRODUCT_NAME "BL616CL_BD_V1.0_EN"
#else
#define PRODUCT_NAME "BL616CL_BD_V1.0"
#endif

/* OTA 服务器配置默认值；产品构建可覆盖。 */
#ifndef OTA_SERVER_HOST
#define OTA_SERVER_HOST        ""
#endif
#ifndef OTA_SERVER_PORT
#define OTA_SERVER_PORT        0
#endif
#ifndef OTA_PRODUCT_CODE
#define OTA_PRODUCT_CODE       ""
#endif
#ifndef OTA_PRODUCT_KEY
#define OTA_PRODUCT_KEY        ""
#endif

/* OTA 设备信息结构 */
typedef struct {
    const char *host;
    int port;
    const char *produce;
    const char *product_key;
} ota_device_info_t;

extern ota_device_info_t g_axk_ota_device_info;

/* 固件版本信息结构（ABI：预编译库引用，布局不可变） */
typedef struct {
    const char *fw_version;
    const char *hw_version;
    const char *product;
} version_info_t;

extern const version_info_t version_info;

/* 会话空闲退出时间 */
#define EXIT_IDEL_TIME_MS (1000 * 20)

#endif /* AXK_RTC_CFG_H */
