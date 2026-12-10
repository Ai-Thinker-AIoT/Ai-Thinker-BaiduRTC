# chips/bl602/patches/ — 芯片补丁

该芯片专属的 SDK 补丁目录。**SDK 源码不改，改动一律以补丁形式放在本目录**，
构建前由 `chips/bl602/apply-patches.sh` 幂等应用，清单见下表。

本目录补丁作用于 `chips/bl602/sdk`（随本芯片维护的 SDK 副本），
内容集中在连接拆除阶段的资源生命周期时序、断言现场取证能力，
以及蓝牙协议栈与网络协议配置。

## 应用方式

```sh
# 构建时自动应用（幂等：已应用则跳过）
make CHIP=bl602

# 也可以手工执行
chips/bl602/apply-patches.sh
```

脚本对每个补丁依次判断：可正向应用 → 应用；反向校验通过 → 视为已应用并跳过；
两者都不成立 → 报错并以非零退出码结束，避免"补丁与 SDK 版本不匹配却继续编译"。

## 补丁清单

| 补丁 | 目标文件 | 修改内容 | 目的 |
|---|---|---|---|
| `0001-blestack-hci_core.patch` | `blestack/src/host/hci_core.c` | 停用顺序改为先删除主机线程（发送/工作队列/接收及协程线程），再释放其队列；移除重复的控制器反初始化调用 | 原顺序先释放队列再删线程，线程仍可能向已释放队列投递，触发队列断言 |
| `0002-blestack-work_q.patch` | `blestack/src/common/work_q.c` | 提交工作项前校验定时器句柄仍属于该工作对象 | 句柄被覆盖或释放后定时器仍可能触发，避免越权提交到已被复用的工作对象 |
| `0003-blestack-bl_port.patch` | `blestack/src/port/bl_port.c` | 队列插入失败、定时器停止失败由断言改为打印现场并继续 | 收尾阶段的这类失败可恢复，断言会直接终止设备；同时保留现场便于定位 |
| `0004-freertos-queue.patch` | `freertos_riscv_ram/queue.c` | 挂起调度器期间带等待时间发送队列时，先打印现场再断言 | 原始断言无输出，保留现场以供复位后定位 |
| `0005-blestack-log.patch` | `blestack/src/common/log.h` | 断言宏携带文件名与行号 | 使断言信息可定位到具体调用点 |
| `0006-blestack-conn.patch` | `blestack/src/host/conn.c` | 连接拆除时不再释放发送队列 | 该队列在拆除期间仍被其它任务使用，释放后再用会读到空/陈旧句柄 |
| `0007-blestack-l2cap.patch` | `blestack/src/host/l2cap.c` | 定时器删除提前到通道销毁之前；遍历通道链表时跳过非法节点 | 原顺序会从已释放内存中读取陈旧定时器句柄；链表被异常写入时跳过错节点 |
| `0008-blestack-smp.patch` | `blestack/src/host/smp.c` | 连接建立时不再整段清零通道结构 | 整段清零会与并发的发送路径冲突，破坏队列与定时器状态 |
| `0009-bfl-bfl_main.patch` | `bl602/bfl_main.c` | 断言回调改为携带文件与行号，并以裸串口输出现场 | 断言现场可经串口获得（绕过日志开关与协议通道） |
| `0010-freertos-portASM.patch` | `freertos_riscv/portable/GCC/RISC-V/portASM.S` | 异常入口将 `mcause`/`mepc`/`mtval` 存入 RETRAM | 异常现场在复位后仍可读取，便于定位跑飞位置 |
| `0011-freertos-FreeRTOSConfig.patch` | `freertos_riscv_ram/config/FreeRTOSConfig.h` | 打开 `INCLUDE_xSemaphoreGetMutexHolder` | 允许查询互斥量的持有者，便于排查长时间占锁 |
| `0012-freertos-tasks.patch` | `freertos_riscv_ram/tasks.c` | 事件链表状态异常时先打印现场再终止 | 同 `0004`，保留现场以供定位 |
| `0014-blestack-config.patch` | `blestack/src/port/include/config.h` | 调整 HCI 发送线程栈、接收缓冲数量与工作队列栈大小 | 按本芯片可用内存调整蓝牙协议栈的资源占用 |
| `0015-lwip-errno-from-libc.patch` | `lwip/lwip-port/config/lwipopts.h` | errno 改由 C 库（newlib）提供，不再由协议栈自带一套 | 两套同名常量在同一编译单元内重复定义会掩盖真实告警；统一由 C 库提供可让协议栈组件与本芯片其余代码共用同一份 errno 定义 |
| `0016-wifi-mgmr-static-stack.patch` | `wifi_manager/bl60x_wifi_driver/wifi_mgmr.c` | `wifi_mgmr_start_background` 改用静态任务栈与 TCB | 启动堆峰值下 3 KB 动态栈创建失败，管理任务不消费消息；静态栈避免分配失败 |
| `0017-lwip-tcpip-stack.patch` | `lwip/lwip-port/config/lwipopts.h` | `TCPIP_THREAD_STACKSIZE` 由 4000 收窄为 1024 | BL602 的 TCP/IP 任务实测峰值 242 字，收窄常驻任务释放约 12 KB 堆 |

说明：`0003`、`0004`、`0007`、`0009`、`0012` 保留诊断输出（断言现场、链表状态），
属崩溃取证能力，输出经裸串口或控制台，不影响正常路径行为。
