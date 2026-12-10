/**
 * @file      axk_config.h
 * @brief     百度RTC 可移植库的全局配置宏。
 * @author    Master-Yang
 * @date      2026-07-21
 * @version   1.0.0
 *
 * 功能与协议行为固定，不提供编译开关：配置项只保留确实影响资源或行为的取值，
 * 不保留定义了但不影响任何代码的宏。
 * 资源与策略类取值集中在下文同名段落，可由芯片档案
 * （chips/<chip>/config/axk_resource_cfg.h）覆写，亦可用编译器命令行（-D）覆盖。
 */

#ifndef AXK_CONFIG_H
#define AXK_CONFIG_H

/* 芯片资源与策略档案：必需文件，由 chips/<chip>/config 提供，缺失即编译失败。
 * 档案先定义，下方默认值以 #ifndef 兜底，故芯片可覆写且默认值来源唯一。 */
#include "axk_resource_cfg.h"

// ============ 日志级别 ============
#define AXK_LOG_LEVEL_NONE   0
#define AXK_LOG_LEVEL_ERROR  1
#define AXK_LOG_LEVEL_WARN   2
#define AXK_LOG_LEVEL_INFO   3
#define AXK_LOG_LEVEL_DEBUG  4

#ifndef AXK_LOG_LEVEL
#ifdef AXK_RELEASE
#define AXK_LOG_LEVEL AXK_LOG_LEVEL_ERROR
#else
#define AXK_LOG_LEVEL AXK_LOG_LEVEL_INFO
#endif
#endif

/* 调试日志颜色：1=按级别/关键字给控制台上色，0=纯文本（自动抓取用）。
 * 只在日志开关 1 下生效；协议通道 printf_at 不经过着色。 */
#ifndef AXK_LOG_COLOR
#define AXK_LOG_COLOR 1
#endif

// ============ 设备标识 ============
/* 设备信息上报给 RTC 服务的芯片与模组标识；默认值为参考目标标识，
 * 各目标在芯片档案中覆写为自身标识。 */
#ifndef AXK_RTC_DEVICE_SOC
#define AXK_RTC_DEVICE_SOC   "bl602"
#endif
#ifndef AXK_RTC_DEVICE_MODEL
#define AXK_RTC_DEVICE_MODEL "Ai-WV01-32S"
#endif

// ============ 音频配置 ============
/* 音频格式由协议固定：上行 40 字节 Opus 帧（20ms）、下行 16kHz 单声道解码为
 * PCM 并按 320 样本（10ms）一块处理；有效取值在器件层与协议常量中给出，
 * 本节不设可调项。下行 PCM 缓冲容量见"资源与策略默认值"段落的 AXK_RING_BUF_SIZE。 */

// ============ WebSocket 配置 ============
/* 连接建立阶段的等待上限见"资源与策略默认值"段落的 AXK_WS_HANDSHAKE_TIMEOUT_MS；
 * 套接字读超时在连接建立时设定，不在本文件配置。 */
#ifndef AXK_WS_WRITE_TIMEOUT_MS
#define AXK_WS_WRITE_TIMEOUT_MS    2000
#endif

/* 心跳应答时限：发出心跳后超过该时长仍无应答，判定链路已静默失效。
 * 10 s 覆盖弱信号下 2.4 s 的 RTT 尖峰，避免单次 PONG 延迟触发误重连。 */
#ifndef AXK_WS_HEARTBEAT_TIMEOUT_MS
#define AXK_WS_HEARTBEAT_TIMEOUT_MS 10000
#endif

// ============ 资源与策略默认值（可被芯片档案覆写） ============
/* 本段取值集中给出默认值；芯片档案只登记与本处不同的项。
 * 定义点必须唯一：不得在 .c 文件中另行定义同名宏。 */

/* 下行 PCM 环形缓冲容量：与起播水位一并决定下行播放的抖动容纳能力。
 * 取缓存 40 块（每块 320B = 10ms，合 400ms），可用 39 块 = 390ms。 */
#ifndef AXK_RING_BUF_SIZE
#define AXK_RING_BUF_SIZE       40
#endif

/* 起播水位（半帧 = 10ms）：起播与停顿回填均不得超过缓冲容量。
 * 取 250ms，覆盖服务端按句送 TTS 与 Wi-Fi 抖动；首响增加约 100ms，
 * 仍在 2s 目标内。 */
#ifndef AXK_PREBUF_START
#define AXK_PREBUF_START        25  /* 250ms：起播水位 */
#endif
#ifndef AXK_PREBUF_REFILL_1
#define AXK_PREBUF_REFILL_1     25  /* 250ms：出现一次停顿后 */
#endif
#ifndef AXK_PREBUF_REFILL_2
#define AXK_PREBUF_REFILL_2     30  /* 300ms：两次停顿后 */
#endif
#ifndef AXK_PREBUF_REFILL_N
#define AXK_PREBUF_REFILL_N     35  /* 350ms：频繁停顿后的深度回填 */
#endif

/* Opus 解码输出缓冲样本数（320 样本/半帧 × 3） */
#ifndef AXK_BUFFER_SAMPLES
#define AXK_BUFFER_SAMPLES      (320 * 3)
#endif

/* WebSocket 分片重组缓冲区大小：受可用连续内存约束，
 * 现值按内存较紧目标在空闲堆中可获得的连续块确定 */
#ifndef AXK_WS_FRAG_BUF_SIZE
#define AXK_WS_FRAG_BUF_SIZE    (4 * 1024)
#endif

/* 握手响应总等待上限：连接建立后服务器长时间不回应视为不可达，
 * 交由上层按连接失败处理，避免连接流程无限期停留 */
#ifndef AXK_WS_HANDSHAKE_TIMEOUT_MS
#define AXK_WS_HANDSHAKE_TIMEOUT_MS 10000
#endif

/* TCP 连接方式：0=非阻塞 connect + select，按 AXK_WS_CONNECT_TIMEOUT_MS 限时；
 * 1=阻塞 connect，由 LWIP 的 TCP 重传上限约束。BL602 的 LWIP 端口对非阻塞
 * 连接返回 errno=88，置 1；BL616CL 保持 0。 */
#ifndef AXK_WS_CONNECT_BLOCKING
#define AXK_WS_CONNECT_BLOCKING      0
#endif
#ifndef AXK_WS_CONNECT_TIMEOUT_MS
#define AXK_WS_CONNECT_TIMEOUT_MS    8000
#endif

/* 发送通道不可用的判定阈值：连续失败帧数，或受阻累计时长，
 * 任一达到即认为链路已无法承载下行数据，交由上层重建连接 */
#ifndef AXK_WS_TX_FAIL_STREAK_MAX
#define AXK_WS_TX_FAIL_STREAK_MAX   3
#endif
#ifndef AXK_WS_TX_STALL_MS
#define AXK_WS_TX_STALL_MS          6000
#endif

/* 音量步进（百分比）：每次上/下调（云端音量指令或按键）的幅度 */
#ifndef AXK_VOLUME_STEP_PCT
#define AXK_VOLUME_STEP_PCT     10
#endif

/* 离线/在线统一命令：动作队列深度与跨来源去重窗口（毫秒） */
#ifndef AXK_VC_QUEUE_DEPTH
#define AXK_VC_QUEUE_DEPTH      4
#endif
#ifndef AXK_VC_DEDUP_WINDOW_MS
#define AXK_VC_DEDUP_WINDOW_MS  3000
#endif
/* 在线时用最近 ASR 文本仲裁离线 KWS 误触发的窗口（毫秒）。 */
#ifndef AXK_VC_ASR_CONFLICT_WINDOW_MS
#define AXK_VC_ASR_CONFLICT_WINDOW_MS 8000
#endif
/* 模糊意图确认后等待用户“要/不要”的窗口（毫秒）。 */
#ifndef AXK_VC_CONFIRM_WINDOW_MS
#define AXK_VC_CONFIRM_WINDOW_MS 10000
#endif
/* 本地 [B]: 打断后延迟多久发 [TTS]，避免 [B] 与 TTS 抢发送/被吞。
 * 延迟过短时多条本地回复只有文本没有声音，故取 200ms 基线。 */
#ifndef AXK_VC_LOCAL_TTS_DELAY_MS
#define AXK_VC_LOCAL_TTS_DELAY_MS 200
#endif
/* 本地已处理回合的晚到 [F] 兜底窗口：按上一句 ASR 文本匹配，避免跨回合执行。 */
#ifndef AXK_VC_TURN_LATE_MS
#define AXK_VC_TURN_LATE_MS     15000
#endif
/* 同一句 final 重复上报的去重窗口：按设备+动作归一化后只执行/回复一次。 */
#ifndef AXK_VC_FINAL_DUP_MS
#define AXK_VC_FINAL_DUP_MS     1200
#endif
/* 本地动作的云端 final 晚到窗口：同一设备+动作+数值在窗口内视为同一句，
 * 不重复执行、不重复挂起回复；云端 final 可能晚到数秒。 */
#ifndef AXK_VC_SAME_ACTION_MS
#define AXK_VC_SAME_ACTION_MS   6000
#endif
/* A2 本地先手：7014 命中后丢弃当前上行语音的短窗口。只覆盖本句剩余，
 * 过长会把下一句一起丢掉。 */
#ifndef AXK_VC_LOCAL_ABORT_MS
#define AXK_VC_LOCAL_ABORT_MS   150
#endif
/* A2 本地先手：本地提示音期间丢弃云端 TTS 的兜底窗口；下一句 final 会提前清除。 */
#ifndef AXK_VC_LOCAL_DISCARD_MS
#define AXK_VC_LOCAL_DISCARD_MS 2500
#endif
/* 7014 命中与最近云端 final 的互斥窗口：final 刚落定时，若 7014 命中的
 * 设备/动作与云端文本不一致，视为 7014 误触发，不执行也不接管本回合。 */
#ifndef AXK_VC_LOCAL_HIT_GUARD_MS
#define AXK_VC_LOCAL_HIT_GUARD_MS 800
#endif
/* 超过此字节数的云端 ASR 文本视为长句/元话语，不本地抢答，交给云端模型。 */
#ifndef AXK_VC_LOCAL_TEXT_MAX
#define AXK_VC_LOCAL_TEXT_MAX   72
#endif
/* 本地去重键缓冲长度，需覆盖 "act:<device>/<action>" 与 "unknown:<对象>"。 */
#ifndef AXK_VC_DUP_KEY_MAX
#define AXK_VC_DUP_KEY_MAX      48
#endif
/* 缺设备/多设备追问后，等待用户只补一句设备名的窗口。 */
#ifndef AXK_VC_INTENT_WINDOW_MS
#define AXK_VC_INTENT_WINDOW_MS 10000
#endif
/* 离线/在线统一命令总开关：BL616CL 打开；BL602 默认关闭以隔离代码与 RAM。 */
#ifndef AXK_UNIFIED_CMD_ENABLE
#define AXK_UNIFIED_CMD_ENABLE  0
#endif

/* 全局环形缓冲底层数组大小（与协议帧缓冲需求一致） */
#ifndef AXK_RINGBUFF_BUF_SIZE
#define AXK_RINGBUFF_BUF_SIZE   512
#endif

/* UART 发送环形缓冲：音频帧约 322 B，取 4096 B 覆盖多帧与 OTA 大块；
 * 满时调用方等待发送中断腾出空间，超时上报错误。 */
#ifndef AXK_UART_TX_RING_SIZE
#define AXK_UART_TX_RING_SIZE   4096
#endif
#ifndef AXK_UART_TX_WAIT_MS
#define AXK_UART_TX_WAIT_MS     100
#endif

/* 7014 原始帧十六进制转储：默认关闭。20ms 一帧时每帧约 120 字符，
 * 占用 115200 控制台一半以上带宽，会阻塞语音任务并造成播报卡顿；
 * 仅在定位串口帧问题时临时改为 1。 */
#ifndef AXK_ASR_FRAME_DUMP
#define AXK_ASR_FRAME_DUMP      0
#endif

/* 联网重连上限：按真实连接尝试计数，达到后播报联网失败并停止自动重连 */
#ifndef AXK_WIFI_MAX_RETRY_COUNT
#define AXK_WIFI_MAX_RETRY_COUNT 10
#endif

/* 断线重连监督的退避节奏：接入点扫描不到目标后，由本端按该周期用已保存凭据
 * 重新发起连接，直到连上或进入配网 */
#ifndef AXK_WIFI_RETRY_MIN_MS
#define AXK_WIFI_RETRY_MIN_MS   5000
#endif
#ifndef AXK_WIFI_RETRY_MAX_MS
#define AXK_WIFI_RETRY_MAX_MS   30000
#endif
#ifndef AXK_WIFI_RETRY_STEP_MS
#define AXK_WIFI_RETRY_STEP_MS  100
#endif

/* 单次连接尝试的上限：应用发起连接后，超过该时长仍没有 GOT_IP 或断开
 * 事件，由重连任务重新发起，避免协议栈不上报事件时业务停在“正在连接”。 */
#ifndef AXK_WIFI_ATTEMPT_TIMEOUT_MS
#define AXK_WIFI_ATTEMPT_TIMEOUT_MS 12000
#endif

/* 断链确认窗口：AP 消失后先等该时长，过滤同一断链产生的重复事件。 */
#ifndef AXK_WIFI_LOST_DEBOUNCE_MS
#define AXK_WIFI_LOST_DEBOUNCE_MS 1000
#endif

/* 7 号“网络异常”的重播间隔。只在两次连接尝试之间播，避免与射频动作重叠。 */
#ifndef AXK_WIFI_PROMPT_7_REPEAT_MS
#define AXK_WIFI_PROMPT_7_REPEAT_MS 30000
#endif

/* 7 号播完后等设备空闲的上限；超时后继续发起连接，避免提示音异常时卡住重连。 */
#ifndef AXK_WIFI_PROMPT_GUARD_MS
#define AXK_WIFI_PROMPT_GUARD_MS 3000
#endif

/* Wi-Fi 链路状态机任务：事件队列深度、栈（字）与优先级。 */
#ifndef AXK_WIFI_FSM_QUEUE_LEN
#define AXK_WIFI_FSM_QUEUE_LEN  16
#endif
#ifndef AXK_TASK_WIFI_FSM_STACK
#define AXK_TASK_WIFI_FSM_STACK 1024
#endif
#ifndef AXK_TASK_WIFI_FSM_PRIO
#define AXK_TASK_WIFI_FSM_PRIO  5
#endif

/* 启动期最低堆水位告警线（字节）：0=不检查。芯片档案按测量值设置；
 * 低于该值说明启动期堆余量回退，需先查明再上板。 */
#ifndef AXK_BOOT_MIN_FREE_HEAP
#define AXK_BOOT_MIN_FREE_HEAP  0
#endif

/* 语音模块上电等待：模块与主板同时上电，先等模块启动，再以版本应答确认就绪。
 * 探测周期与上限共同决定最坏等待时长（合计约 2 秒），未应答也继续启动流程。 */
#ifndef AXK_VB6824_BOOT_WAIT_MS
#define AXK_VB6824_BOOT_WAIT_MS     1000
#endif
#ifndef AXK_VB6824_READY_PROBE_MS
#define AXK_VB6824_READY_PROBE_MS   100
#endif
#ifndef AXK_VB6824_READY_PROBE_MAX
#define AXK_VB6824_READY_PROBE_MAX  10
#endif

/* 任务栈与优先级：栈单位为字（32 位平台 1 字 = 4 字节）。
 * 取值依据栈高水位测量值（最深时刻的剩余量）。
 * 注意：该字段按字计，字节数 = 取值 × 4。 */
#ifndef AXK_TASK_MAIN_ENTRY_STACK
#define AXK_TASK_MAIN_ENTRY_STACK   2560        /* 10 KB：启动编排 */
#endif
#ifndef AXK_TASK_MAIN_ENTRY_PRIO
#define AXK_TASK_MAIN_ENTRY_PRIO    14
#endif

#ifndef AXK_TASK_PROV_SWITCH_STACK
#define AXK_TASK_PROV_SWITCH_STACK  2048        /* 8 KB：配网模式切换 */
#endif
#ifndef AXK_TASK_PROV_SWITCH_PRIO
#define AXK_TASK_PROV_SWITCH_PRIO   15
#endif
/* 配网切换任务是否预分配静态栈：该任务进入配网时创建，紧随其后的 BLE
 * 协议栈初始化需要大块堆内存；RAM 紧张的芯片把任务栈移出堆，避免初始化
 * 阶段堆不足。默认关闭，按芯片登记。 */
#ifndef AXK_TASK_PROV_SWITCH_STATIC_STACK
#define AXK_TASK_PROV_SWITCH_STATIC_STACK 0
#endif

#ifndef AXK_TASK_SESSION_STACK
#define AXK_TASK_SESSION_STACK      512         /* 2 KB：一次会话的生命周期 */
#endif
#ifndef AXK_TASK_SESSION_PRIO
#define AXK_TASK_SESSION_PRIO       5
#endif

#ifndef AXK_TASK_PLAY_STACK
#define AXK_TASK_PLAY_STACK         1536        /* 6 KB：下行播放 */
#endif
#ifndef AXK_TASK_PLAY_PRIO
#define AXK_TASK_PLAY_PRIO          5
#endif

#ifndef AXK_TASK_READ_STACK
#define AXK_TASK_READ_STACK         3072        /* 12 KB：服务器读取 */
#endif
#ifndef AXK_TASK_READ_PRIO
#define AXK_TASK_READ_PRIO          5
#endif

#ifndef AXK_TASK_CONN_STACK
#define AXK_TASK_CONN_STACK         2048        /* 8 KB：连接管理 */
#endif
#ifndef AXK_TASK_CONN_PRIO
#define AXK_TASK_CONN_PRIO          5
#endif

#ifndef AXK_TASK_VOICE_READ_STACK
#define AXK_TASK_VOICE_READ_STACK   4096        /* 16 KB：语音协议读取 */
#endif
#ifndef AXK_TASK_VOICE_READ_PRIO
#define AXK_TASK_VOICE_READ_PRIO    10
#endif

#ifndef AXK_TASK_SYS_PLAY_STACK
#define AXK_TASK_SYS_PLAY_STACK     3072        /* 12 KB：本地提示音播放 */
#endif
#ifndef AXK_TASK_SYS_PLAY_PRIO
#define AXK_TASK_SYS_PLAY_PRIO      15
#endif

/* 音频上行任务：与 UART 读取任务解耦，WS 写阻塞时不占用 ASR 结果读取。
 * 队列深度按 60 ms 一帧取 4 帧（约 0.24 s），满队列丢弃新帧。
 * 栈高水位 933/1024 字（仅用约 91 字），故取 512 字（2 KB）。 */
#ifndef AXK_TASK_UPLINK_STACK
#define AXK_TASK_UPLINK_STACK       512
#endif
#ifndef AXK_TASK_UPLINK_PRIO
#define AXK_TASK_UPLINK_PRIO        6
#endif
#ifndef AXK_UPLINK_QUEUE_DEPTH
#define AXK_UPLINK_QUEUE_DEPTH      4
#endif
#ifndef AXK_UPLINK_FRAME_MAX
#define AXK_UPLINK_FRAME_MAX        128
#endif

/* 产测结果等待任务：只在工厂模式期间存在，负责等待 01/88 结果和
 * 退出后的重新就绪探测；栈单位为字节（axk_task_create 入参）。 */
#ifndef AXK_TASK_FACTORY_STACK
#define AXK_TASK_FACTORY_STACK      2048        /* 2 KB：产测结果等待 */
#endif
#ifndef AXK_TASK_FACTORY_PRIO
#define AXK_TASK_FACTORY_PRIO       5
#endif

/* 联网 OTA（OTA 平台下发）任务与 HTTP 客户端取值。
 * 任务只在实现联网 OTA 的目标上创建；任务函数由预编译 OTA 库或芯片层提供。
 * 默认栈深保持通用取值，芯片档案可按自身资源覆写。 */
#ifndef AXK_TASK_WIFI_OTA_STACK
#define AXK_TASK_WIFI_OTA_STACK     1024        /* 4 KB：联网 OTA 任务 */
#endif
#ifndef AXK_OTA_HTTP_BUF_SIZE
#define AXK_OTA_HTTP_BUF_SIZE       1024        /* HTTP 头与固件接收缓冲（字节） */
#endif
#ifndef AXK_OTA_HTTP_CONNECT_TIMEOUT_MS
#define AXK_OTA_HTTP_CONNECT_TIMEOUT_MS 10000   /* DNS 与 TCP 建连上限 */
#endif
#ifndef AXK_OTA_HTTP_RECV_TIMEOUT_MS
#define AXK_OTA_HTTP_RECV_TIMEOUT_MS    30000   /* 单次套接字读取上限 */
#endif
#ifndef AXK_OTA_HTTP_PEER_WAIT_MS
#define AXK_OTA_HTTP_PEER_WAIT_MS       180000  /* 等待语音模块串口 OTA 完成上限 */
#endif
#ifndef AXK_OTA_HTTP_SETTLE_MS
#define AXK_OTA_HTTP_SETTLE_MS          1500    /* 联网后等待 DNS/路由就绪 */
#endif
#ifndef AXK_OTA_HTTP_CONNECT_RETRY
#define AXK_OTA_HTTP_CONNECT_RETRY      3       /* 建连失败重试次数（含首次） */
#endif
#ifndef AXK_OTA_HTTP_RETRY_DELAY_MS
#define AXK_OTA_HTTP_RETRY_DELAY_MS     1000    /* 重试间隔基数，按次数线性退避 */
#endif
#ifndef AXK_OTA_HTTP_PROV_WAIT_MS
#define AXK_OTA_HTTP_PROV_WAIT_MS       30000   /* 等待网页配网收尾上限，避免抢套接字/内存 */
#endif
/* 联网 OTA 查询冷却：同一窗口内重复 GOT_IP/重连不再查平台，避免每次配网
 * 都串一次 HTTP 查询。10 分钟兼顾 OTA 发现延迟与建连速度。 */
#ifndef AXK_OTA_CHECK_COOLDOWN_MS
#define AXK_OTA_CHECK_COOLDOWN_MS       600000
#endif
#ifndef AXK_OTA_HTTP_ATTEMPT_MAX
#define AXK_OTA_HTTP_ATTEMPT_MAX        3       /* 整包下载尝试次数（含首次） */
#endif

/* OTA 系统提示音索引（与产品语音表一致）：22 正在升级 / 23 升级成功 / 24 升级失败。
 * 联网 OTA 与语音模组串口 OTA 共用同一组提示音。 */
#ifndef AXK_OTA_VOICE_UPDATING
#define AXK_OTA_VOICE_UPDATING  22
#endif
#ifndef AXK_OTA_VOICE_OK
#define AXK_OTA_VOICE_OK        23
#endif
#ifndef AXK_OTA_VOICE_FAIL
#define AXK_OTA_VOICE_FAIL      24
#endif

/* 恢复出厂设置：BOOT 键长按触发（仅 BL616CL 启用）。长按期间不驱动 LED，
 * 达到 5 秒后进入恢复流程。 */
#ifndef AXK_FACTORY_RESET_ENABLE
#define AXK_FACTORY_RESET_ENABLE 0
#endif
#ifndef AXK_FACTORY_KEY_POLL_MS
#define AXK_FACTORY_KEY_POLL_MS     20      /* 按键轮询周期 */
#endif
#ifndef AXK_FACTORY_KEY_HOLD_MS
#define AXK_FACTORY_KEY_HOLD_MS     10000   /* 长按判定阈值（10 秒，避免误触） */
#endif
#ifndef AXK_FACTORY_KEY_DEBOUNCE
#define AXK_FACTORY_KEY_DEBOUNCE    3       /* 连续稳定采样次数 */
#endif
#ifndef AXK_TASK_FACTORY_KEY_STACK
#define AXK_TASK_FACTORY_KEY_STACK  384     /* 按键任务栈（字） */
#endif
#ifndef AXK_TASK_FACTORY_KEY_PRIO
#define AXK_TASK_FACTORY_KEY_PRIO   3
#endif

/* 恢复流程任务：复用联网 OTA 的下载链路，栈深与优先级取同一档。 */
#ifndef AXK_TASK_FACTORY_RESET_STACK
#define AXK_TASK_FACTORY_RESET_STACK 2048   /* 恢复流程任务栈（字） */
#endif
#ifndef AXK_TASK_FACTORY_RESET_PRIO
#define AXK_TASK_FACTORY_RESET_PRIO  14
#endif

/* 恢复出厂提示音索引：47 请先配网 / 48 恢复出厂中 / 49 已恢复出厂 / 50 恢复失败。 */
#ifndef AXK_FACTORY_VOICE_NEED_PROV
#define AXK_FACTORY_VOICE_NEED_PROV 47
#endif
#ifndef AXK_FACTORY_VOICE_STARTING
#define AXK_FACTORY_VOICE_STARTING  48
#endif
#ifndef AXK_FACTORY_VOICE_DONE
#define AXK_FACTORY_VOICE_DONE      49
#endif
#ifndef AXK_FACTORY_VOICE_FAIL
#define AXK_FACTORY_VOICE_FAIL      50
#endif

/* 提示音播完等待上限与重启前留白：等待“正在播放”标志清零，超时也继续重启；
 * 留白让语音模块把最后一帧送完，避免重启截断尾音。 */
#ifndef AXK_FACTORY_PROMPT_WAIT_MS
#define AXK_FACTORY_PROMPT_WAIT_MS  15000
#endif
#ifndef AXK_FACTORY_REBOOT_DELAY_MS
#define AXK_FACTORY_REBOOT_DELAY_MS 1000
#endif

/* 设备激活提示音时序：GOT_IP 后等待多久播“激活中”、缺参数多久播“激活失败”、
 * 重连断线多久才提示、连续失败几次播“网络异常”。 */
#ifndef AXK_PROMPT_GOT_IP_DELAY_MS
#define AXK_PROMPT_GOT_IP_DELAY_MS      1500
#endif
#ifndef AXK_PROMPT_WAIT_PARAM_MS
#define AXK_PROMPT_WAIT_PARAM_MS        20000
#endif
#ifndef AXK_PROMPT_RECONNECT_GUARD_MS
#define AXK_PROMPT_RECONNECT_GUARD_MS   5000
#endif
#ifndef AXK_PROMPT_NET_FAIL_COUNT
#define AXK_PROMPT_NET_FAIL_COUNT       3
#endif

/* 离线设备命令命中后抑制云端回复的窗口，单位毫秒；覆盖云端晚到的 ASR/LLM/TTS。
 * 本地同时丢弃 TTS，窗口结束发 [B]:[END] 并恢复。 */
#ifndef AXK_CLOUD_REPLY_SUPPRESS_MS
#define AXK_CLOUD_REPLY_SUPPRESS_MS    1500
#endif

/* 云端 ASR 也听到离线设备命令时，延长抑制窗口，覆盖晚到的 LLM/TTS。
 * 该窗口同时是服务端 [B]:[BEGIN] 的阻塞时长；不宜过长，否则用户必须
 * 等 [B]:[END] 才能说下一句。1.5s 与本地短回复匹配。 */
#ifndef AXK_CLOUD_REPLY_LATE_MS
#define AXK_CLOUD_REPLY_LATE_MS        1500
#endif

/* 歧义/能力边界追问命中后抑制云端回复：云端可能回“好的，已关闭”等矛盾内容，
 * 需要覆盖其晚到的 LLM/TTS；云端回复可能晚到约 3.3s。 */
#ifndef AXK_VC_CLARIFY_SUPPRESS_MS
#define AXK_VC_CLARIFY_SUPPRESS_MS     5000
#endif

/* 云端 ASR final 后关闭上行，TTS_END/IDLE 再打开；无 TTS 时用该值兜底重开。
 * 对应百度语音对话模式“唤醒词打断”的 ASR finish 关 MIC、TTS_END 开 MIC。 */
#ifndef AXK_ASR_HOLD_MS
#define AXK_ASR_HOLD_MS                5000
#endif

/* 会话退出后再次唤醒的冷却窗口：避免 0.x 秒内复用连接启动新会话导致 RTC 断连。
 * 窗口内的唤醒置 pending，由定时器/连接 READY 后补建。 */
#ifndef AXK_SESSION_COOLDOWN_MS
#define AXK_SESSION_COOLDOWN_MS        2000
#endif

/* 同一设备命令在离线 0xAC 与云端 ASR 两条路径重复到达时的去重窗口，单位毫秒。
 * 先到者执行并标记，后到者在窗口内只打日志，避免灯/JSON/回复执行两次。 */
#ifndef AXK_VOICE_DUP_WINDOW_MS
#define AXK_VOICE_DUP_WINDOW_MS        1500
#endif

/* MCP 模式下等待 MCU mcp-responsive 的上限：超时按执行失败处理并播提示音。 */
#ifndef AXK_MCP_RESPONSE_TIMEOUT_MS
#define AXK_MCP_RESPONSE_TIMEOUT_MS    5000
#endif

/* MCP 执行失败/超时的提示音索引（46：操作失败）。 */
#ifndef AXK_VOICE_MCP_FAIL_REPLY
#define AXK_VOICE_MCP_FAIL_REPLY       46
#endif

/* 云端 TTS 自然播完后的本地命令窗口续期：TTS 播放结束（下行缓冲排空）后等待
 * 该时长再通知语音模组，避开多句回复之间的短间隙；模组收到后重置 20 秒窗口，
 * 窗口已过期时静默恢复命令组。 */
#ifndef AXK_LOCAL_CMD_RENEW_DELAY_MS
#define AXK_LOCAL_CMD_RENEW_DELAY_MS   300
#endif

/* 产测结果（含超时）返回后自动退出延时，单位毫秒；0 表示保持测试模式
 * 等待显式退出（供需要保持状态的产测夹具使用）。 */
#ifndef AXK_FACTORY_AUTO_EXIT_MS
#define AXK_FACTORY_AUTO_EXIT_MS    1000
#endif

/* 产测测试音：由主机经 PCM 0x20/0x81 发送 500 Hz 正弦，
 * 16 kHz/16 bit，10 ms 320 字节一帧，持续 5.8 秒。 */
#ifndef AXK_FACTORY_TONE_MS
#define AXK_FACTORY_TONE_MS         5800
#endif
#ifndef AXK_FACTORY_TONE_FRAME_MS
#define AXK_FACTORY_TONE_FRAME_MS   10
#endif

/* 产测测试音 PCM 幅度（百分比）：100% 满幅；70% 降低响度，
 * 判定端按 ADC 能量比较，取值需保留足够余量。 */
#ifndef AXK_FACTORY_TONE_AMPLITUDE_PCT
#define AXK_FACTORY_TONE_AMPLITUDE_PCT 70
#endif

/* 连接管理节奏（毫秒）：心跳间隔与重连退避。重连按退避递增至上限，
 * 连续失败达到上限后停止自动重连并等待用户重新配网。 */
#ifndef AXK_CONN_PING_INTERVAL_MS
#define AXK_CONN_PING_INTERVAL_MS   30000       /* 心跳间隔 */
#endif
#ifndef AXK_CONN_RECONNECT_MIN_MS
#define AXK_CONN_RECONNECT_MIN_MS   1000        /* 退避起始与重置值 */
#endif
/* 退避上限 10 s：弱 RF 链路恢复后最长等 10 s 即可重连；30 s 会让用户
 * 误以为设备已经停止重试。 */
#ifndef AXK_CONN_RECONNECT_MAX_MS
#define AXK_CONN_RECONNECT_MAX_MS   10000       /* 退避上限 */
#endif

/* 链路质量日志：正常时每 N 次心跳打印一次；RSSI/RTT 越界或
 * 丢帧/播放欠载增加时立即打印，避免稳定链路每 30 s 刷屏。 */
#ifndef AXK_CONN_LINK_LOG_EVERY
#define AXK_CONN_LINK_LOG_EVERY     10
#endif
/* OTA 排他期：连接管理等待语音模块串口 OTA 与联网 OTA 串行完成的上限。
 * 两者合计可能超过 2 分钟，取 4 分钟；超时仍放行，避免永久不建连。 */
#ifndef AXK_CONN_OTA_WAIT_TIMEOUT_MS
#define AXK_CONN_OTA_WAIT_TIMEOUT_MS 240000
#endif
#ifndef AXK_CONN_LINK_RSSI_WARN_DBM
#define AXK_CONN_LINK_RSSI_WARN_DBM (-75)
#endif
#ifndef AXK_CONN_LINK_RTT_WARN_MS
#define AXK_CONN_LINK_RTT_WARN_MS   300
#endif

/* 网页配网：服务任务与页面接口的取值。
 * 会话资源在启动时分配、退出时释放，未提供热点能力的目标不会为其占用内存；
 * 取值放在此处以便按芯片调整。 */
#ifndef AXK_WEBPROV_TASK_STACK
#define AXK_WEBPROV_TASK_STACK      2048        /* HTTP 与 DNS 服务任务栈（字） */
#endif
#ifndef AXK_WEBPROV_TASK_PRIO
#define AXK_WEBPROV_TASK_PRIO       10
#endif
#ifndef AXK_WEBPROV_HTTP_PORT
#define AXK_WEBPROV_HTTP_PORT       80          /* 配网页与接口端口 */
#endif
#ifndef AXK_WEBPROV_DNS_PORT
#define AXK_WEBPROV_DNS_PORT        53          /* 强制门户 DNS 应答端口 */
#endif
#ifndef AXK_WEBPROV_TICK_MS
#define AXK_WEBPROV_TICK_MS         500         /* 状态机推进与 select 超时周期 */
#endif
#ifndef AXK_WEBPROV_CONNECT_DELAY_MS
#define AXK_WEBPROV_CONNECT_DELAY_MS 1200       /* 提交响应发出后延时再停热点建连（毫秒）：
                                                 * 300 ms 时跨信道会赶在手机收完响应前停热点，
                                                 * 页面请求悬停、按钮一直转圈 */
#endif
#ifndef AXK_WEBPROV_REQ_MAX
#define AXK_WEBPROV_REQ_MAX         1024        /* HTTP 请求缓冲（字节） */
#endif
#ifndef AXK_WEBPROV_PATH_MAX
#define AXK_WEBPROV_PATH_MAX        64          /* 请求行路径缓冲（字节）：须容纳各系统最长的探测路径
                                                 * （/library/test/success.html 共 26 字符），
                                                 * 缓冲不足会截断成不匹配任何探测项的前缀，
                                                 * 强制门户因此对 iOS/Windows 静默失效 */
#endif
#ifndef AXK_WEBPROV_RESP_MAX
#define AXK_WEBPROV_RESP_MAX        4096        /* HTTP 响应缓冲（字节）：需容纳网络列表（含转义）与内联页面 */
#endif
#ifndef AXK_WEBPROV_IO_TIMEOUT_MS
#define AXK_WEBPROV_IO_TIMEOUT_MS   3000        /* 发送单块响应的等待上限（毫秒） */
#endif
#ifndef AXK_WEBPROV_ACCEPT_TIMEOUT_MS
#define AXK_WEBPROV_ACCEPT_TIMEOUT_MS 600       /* 等待请求行的上限：浏览器预连接不发请求时不空等 */
#endif
#ifndef AXK_WEBPROV_TOKEN_HEX
#define AXK_WEBPROV_TOKEN_HEX       16          /* 会话口令长度（十六进制字符数） */
#endif
#ifndef AXK_WEBPROV_AP_CACHE_MAX
#define AXK_WEBPROV_AP_CACHE_MAX    24          /* 一次扫描最多缓存的网络数 */
#endif
#ifndef AXK_WEBPROV_JSON_APS_MAX
#define AXK_WEBPROV_JSON_APS_MAX    16          /* 页面列表中最多列出的网络数 */
#endif
#ifndef AXK_WEBPROV_LISTEN_BACKLOG
#define AXK_WEBPROV_LISTEN_BACKLOG  8           /* 监听队列长度（浏览器会并发开多条连接） */
#endif
#ifndef AXK_WEBPROV_AP_SCAN_SETTLE_MS
#define AXK_WEBPROV_AP_SCAN_SETTLE_MS 800       /* 预扫描结束到起热点的收尾等待 */
#endif
#ifndef AXK_WEBPROV_CONNECT_TIMEOUT_MS
#define AXK_WEBPROV_CONNECT_TIMEOUT_MS 30000    /* 单次连接等待上限 */
#endif
#ifndef AXK_WEBPROV_AP_TIMEOUT_MS
#define AXK_WEBPROV_AP_TIMEOUT_MS   120000      /* 无交互时的静置上限；页面每次请求都会续期 */
#endif
#ifndef AXK_WEBPROV_SUCCESS_MAX_HOLD_MS
#define AXK_WEBPROV_SUCCESS_MAX_HOLD_MS 10000   /* 成功后页面/热点保留 10 秒：用户可点
                                                 * “完成”提前关；不点则到时自动关。
                                                 * 不再等激活提示播完就提前收尾。 */
#endif

/* BLE 配网回退：芯片没有网页配网能力时回退 BLUFI。默认 1 供仅有蓝牙的芯片使用；
 * BL616CL 在芯片档案中覆写为 0，配合构建开关裁掉蓝牙协议栈。 */
#ifndef AXK_PROV_BLE_FALLBACK
#define AXK_PROV_BLE_FALLBACK       1
#endif

/* 电池检测采样：EN 拉高后等待分压节点稳定的时间，以及单次采样的平均次数。
 * 节点没有滤波电容，5 ms 足够；8 次取平均抑制 ADC 噪声。 */
#ifndef AXK_BAT_ADC_SETTLE_MS
#define AXK_BAT_ADC_SETTLE_MS       5
#endif
#ifndef AXK_BAT_ADC_SAMPLES
#define AXK_BAT_ADC_SAMPLES         8
#endif

// ============ RTOS 配置 ============
/* RTOS 类型：默认 FreeRTOS；改用其它 RTOS 时在芯片档案中覆写本宏 */
#ifndef AXK_RTOS_TYPE
#define AXK_RTOS_TYPE  AXK_RTOS_FREERTOS
#endif

/* 定义 AXK_RELEASE 以移除调试检查与冗余日志输出 */
/* #define AXK_RELEASE  */

#endif /* AXK_CONFIG_H */
