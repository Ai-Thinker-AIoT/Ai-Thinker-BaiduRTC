/**
 * @file      axk_resource_cfg.h
 * @brief     BL616CL 芯片资源与策略档案。
 * @author    Master-Yang
 * @date      2026-09-21
 * @version   1.0.0
 *
 * 本文件是该芯片的资源与策略取值档案，由 core/api/axk_config.h 在文件顶部包含，
 * 使共享代码在本芯片上取到本芯片的取值。
 *
 * 约定：
 * - 只登记与 core 默认值**不同**的项；未登记项继续使用 core/api/axk_config.h 中的
 *   默认值（均为 #ifndef 兜底），因此本文件即"该芯片与通用取值的差异清单"；
 * - 资源类（缓冲大小、栈深、优先级、RAM 预算）与策略类（超时、阈值、功能开关）
 *   常量必须在本文件登记；不得在 .c 文件中定义资源类宏；
 * - 本文件缺失会导致编译失败，不做静默回落（由 tools/check-arch.sh 校验存在性）。
 */

#ifndef AXK_RESOURCE_CFG_H
#define AXK_RESOURCE_CFG_H

/* 本芯片与 core 默认值不同的项在此登记。 */

/* 语音协议读取任务栈：最深用法约 1.3 KB（覆盖启动握手、对话、音乐与打断
 * 路径），默认值 16 KB 余量过大，收窄至 8 KB——仍约为峰值的 6 倍。 */
#define AXK_TASK_VOICE_READ_STACK   2048

/* 启动编排任务栈：最深用法约 1 KB（覆盖上电提示音、联网与授权校验），
 * 默认值 10 KB 收窄至 4 KB。 */
#define AXK_TASK_MAIN_ENTRY_STACK   1024

/* 联网 OTA 任务栈：DNS 解析、HTTP 头解析与 flash 写入路径叠加使用，
 * 默认 4 KB 余量偏紧，本芯片放宽到 8 KB。 */
#define AXK_TASK_WIFI_OTA_STACK     2048

/* 网页配网任务栈：最深用法 431 字（约 1.7 KB，覆盖扫描、页面接口与
 * 提交路径），默认 8 KB 余量过大；收窄到 4 KB 仍余约 2.3 KB。配网连接
 * 期间堆余量紧张，栈占用的每一 KB 都直接影响 WiFi 驱动的缓冲申请。 */
#define AXK_WEBPROV_TASK_STACK      1024

/* 设备信息上报：BL616CL 模组的型号字符串。缺省按 M64P 基线，
 * M64L 用 AXK_BOARD_M64L 单独覆盖。 */
#define AXK_RTC_DEVICE_SOC          "bl616cl"
#ifdef AXK_BOARD_M64L
#define AXK_RTC_DEVICE_MODEL        "Ai-M64L-32S"
#else
#define AXK_RTC_DEVICE_MODEL        "Ai-M64P-32S"
#endif

/* 616CL 以网页配网为唯一入口，不编入蓝牙协议栈，也不回退 BLUFI。 */
#define AXK_PROV_BLE_FALLBACK       0

/* BOOT 长按 10 秒触发恢复出厂（GPIO36）。 */
#define AXK_FACTORY_RESET_ENABLE    1

#endif /* AXK_RESOURCE_CFG_H */
