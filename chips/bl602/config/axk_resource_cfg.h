/**
 * @file      axk_resource_cfg.h
 * @brief     BL602 芯片资源与策略档案。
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

/* 语音协议读取任务栈：stack-hwm 显示最小剩余 1846 字（原栈 2048 字），即峰值
 * 用到约 202 字（0.8 KB）；取 4 KB 后剩余 822 字（80%）。收窄同时为启动堆
 * 让出 4 KB 静态 RAM——本芯片启动期堆最低仅 3~4 KB，Wi-Fi 任务必须能创建。 */
#define AXK_TASK_VOICE_READ_STACK   1024

/* 连接管理任务栈：峰值 2510 字（9.8 KB）出现在每次启动的授权校验路径上
 * （本芯片的授权校验走软件密码学，调用栈明显深于走硬件密码学的另一目标）。
 * 该任务会自删重建、水位按实例清零，因此取值必须覆盖这条最深路径：
 * 取 14 KB 使余量约 30%（判据 ≥25%），代价 4 KB 静态 RAM。 */
#define AXK_TASK_CONN_STACK         3584

/* 启动编排任务栈：最小剩余 2298 字（原栈 2560 字），即峰值用到 262 字
 * （约 1 KB）；取 4 KB 后剩余 762 字（74%）。该任务与 Wi-Fi 初始化重叠，
 * 收窄可为 Wi-Fi 管理任务创建和首次连接释放约 6 KB 堆。 */
#define AXK_TASK_MAIN_ENTRY_STACK   1024

/* 提示音播放任务栈：最小剩余 1242 字（原栈 3072 字），即峰值用到 1830 字
 * （约 7.3 KB）。取 10 KB 后剩余 730 字（28.5%），满足 ≥25% 判据。
 * 收窄同时把 2 KB 静态 RAM 还给启动堆（本芯片启动期堆最低仅 3~4 KB）。 */
#define AXK_TASK_SYS_PLAY_STACK     2560

/* 启动期最低堆水位告警线：最低 3448 字节（Wi-Fi 连接建立后）。
 * 低于 3072 说明启动期堆余量回退，需先查明再上板。 */
#define AXK_BOOT_MIN_FREE_HEAP      3072

/* RTC 的 WebSocket 连接：本芯片 LWIP 端口对非阻塞 connect + select
 * 返回 errno=88（ENOSYS/ENOTSOCK），改用阻塞 connect。 */
#define AXK_WS_CONNECT_BLOCKING     1

#endif /* AXK_RESOURCE_CFG_H */
