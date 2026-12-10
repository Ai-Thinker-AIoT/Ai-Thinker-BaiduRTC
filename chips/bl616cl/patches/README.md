# chips/bl616cl/patches/ — 芯片补丁

该芯片专属的 SDK 补丁目录。**SDK 源码不改，改动一律以补丁形式放在本目录**，
构建前由 `chips/bl616cl/apply-patches.cmake` 幂等应用，清单见下表。

注意：`vendor/bouffalo_sdk` 是多芯片共用 SDK，对其修改会影响所有使用该 SDK 的芯片，
补丁需保持与芯片无关，或按芯片条件化；单芯片补丁优先落在本目录。

## 应用方式

```sh
# 构建时自动应用（幂等：已应用则跳过）
make CHIP=bl616cl

# 也可以手工执行（cmake 用 SDK 自带的那份，系统 PATH 中未必有 cmake）
vendor/bouffalo_sdk/tools/cmake/bin/cmake -P chips/bl616cl/apply-patches.cmake
```

脚本对每个补丁依次判断：可正向应用 → 应用；反向校验通过 → 视为已应用并跳过；
两者都不成立 → 报错并中止构建，避免"补丁与 SDK 版本不匹配却继续编译"。

## 补丁清单

| 补丁 | 目标文件 | 修改内容 | 目的 |
|---|---|---|---|
| `0001-sdk-printf-gating.patch` | `components/libc/printf.c` | `printf`/`puts`/`putchar` 增加应用侧调试开关门控（`printf_enble`），`printf` 输出转交着色函数 | 使 `log-enable 0` 时控制台输出与产品固件一致安静；`log-enable 1` 时按关键字着色 |
| `0001-sdk-printf-gating.patch` | `components/wireless/macsw_plat.c` | `wifi_syslog()` 增加同一调试开关门控；对 `STA_UNK_DATA` 调试行直接返回 | 同上，覆盖 Wi-Fi 驱动侧日志；配网成功后手机残留帧的逐帧打印会占满控制台并挤占音频任务，帧本身已由 MAC 丢弃，发布版屏蔽 |
| `0002-dhcpd-dns-server.patch` | `components/net/lwip/lwip/src/apps/dhcpd/dhcp_server_raw.c` | ① `DHCPD_MAX_DNS_SERVER_NUM` 由 `0` 改为 `1`；② 去掉 `DHCP_DNS_SERVER_IP` 的 `"0.0.0.0"` 兜底定义；③ `dhcp_server_op_dns_server()` 的空闲槽位判定由下标真假改为 `< 0`／`>= 0` | ① 槽位数为 0 时 `dnsserver[]` 是零长数组、打包循环一次都不执行，`dhcpd_add_dns_server()` 永远写不进去；② 原兜底使 `#ifdef DHCP_DNS_SERVER_IP` 恒为真，打包时无条件走"外部配置了固定 DNS"分支并下发硬编码的 `0.0.0.0`，"未配置则用网关地址"分支成为死代码——终端只拿到 `0.0.0.0`，无法解析探测域名、强制门户不弹窗；③ 下标 0 会被判为假，同一缺陷。**v2.3.35 未修此处**（该文件仅改了 `dhcpd_start()` 里一行调试打印格式），升级后本补丁仍需保留 |
| `0006-sdk-vprintf-gating.patch` | `components/libc/vprintf.c` | `vprintf()` 增加同一调试开关门控，输出转交着色函数 | `wl80211_printf`、`btblecontroller_printf` 等经 `vprintf` 输出的 Wi-Fi/BLE 驱动日志在 `log-enable 0` 下静默；`log-enable 1` 时按关键字着色；协议通道改由 `printf_at` 直接调用 `console_vsnprintf`，不受影响 |
| `0007-coredump-wdt-feed.patch` | `components/utils/coredump/coredump.c` | 增加弱符号 `coredump_wdt_feed()`，每打印 1 KB 调用一次 | 115200 波特率下完整 coredump 约 46 秒，默认 5 秒看门狗会在打印完成前复位，崩溃任务栈与回溯丢失；应用层 `core/port/bl616cl/axk_pal_wdt.c` 提供强符号喂狗 |
| `0008-wl80211-getter-null-params.patch` | `components/wireless/wl80211/include/wl80211.h`、`components/wireless/wl80211/wifi_mgmr.c` | 四个 STA getter 的 `assert(last_connect_params != NULL)` 改为返回 `-1`；速率配置在指针为空时跳过 STA 分支 | WL80211 在断开/延迟 `STA_CONNECTED` 事件窗口里可能出现 `link_up=1` 但 `last_connect_params=NULL`；原实现直接 assert 导致整机复位。改为返回错误码后，调用方可按“未连接”处理 |

说明：v2.3.40 起 SDK 的 `pvPortMalloc()` 已改为 `kmalloc_prefer()`
（OCRAM→WRAM→PSRAM 依次回退），原 `0004-freertos-heap-any-fallback.patch`
的目的由上游实现覆盖，升级 SDK 时移除。

说明：补丁落在多芯片共用 SDK 中，按芯片无差别生效；调试开关语义本身与芯片无关，
故保持共用。开关变量 `printf_enble` 由应用层定义（控制台 `log-enable` 命令读写），
协议通道由应用层 `printf_at` 直接调用 `console_vsnprintf` 输出，不经过 `vprintf`。
`0001`/`0006` 把 `printf`/`vprintf` 接到 `chips/bl616cl/hal/axk_log_color.c` 的
着色函数；颜色由 `AXK_LOG_COLOR` 控制，默认开启，自动抓取日志时可置 0 关闭。
着色只在 `log-enable 1` 下出现，`log-enable 0` 仍在门控处直接返回。
