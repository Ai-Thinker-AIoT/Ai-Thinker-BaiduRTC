# chips/bl616cl/hal/ — 平台层接口实现

承载 `app/hal/api/` 定义的 HAL 契约在本芯片上的实现。HAL 实现文件以
`axk_hal_<模块>_bl616cl.c` 命名，芯片适配文件按功能命名。
本目录编译进 `libaxk_hal_bl616cl`（源文件清单见 `CMakeLists.txt`）。

文件与职责：

| 文件 | 内容 |
|---|---|
| `axk_hal_boot_bl616cl.c` | 系统生命周期契约（系统初始化 / 软件复位 / 复位原因 / SDK 版本） |
| `axk_hal_flash_bl616cl.c` | 分区契约（分区查询 / 擦写读 / OTA 启动槽切换） |
| `axk_hal_random_bl616cl.c` | 硬件随机数契约（安全引擎 TRNG） |
| `axk_hal_uart_bl616cl.c` | 串口契约与 ABI 出口（环形缓冲 + TX FIFO 中断发送，FIFO/RTO 中断接收） |
| `axk_hal_wifi_bl616cl.c` | 无线契约（扫描 / 关联 / 事件交付 / 配网热点与门户 DNS） |
| `axk_hal_ble_bl616cl.c` | 蓝牙契约（GATT 服务表注册 / 连接事件 / 广播透传） |
| `axk_http_ota.c` | 联网 OTA（`http_ota_task` 强符号：版本查询、分块下载、启动槽切换） |
| `axk_cli_compat.c` | 控制台命令契约（命令表注册、单行切分与回调分发；`printf_at` 输出入口） |
| `axk_abi_compat.c` | 补齐供应商 SDK 的 `bl_rand` 符号（以弱符号提供，取硬件随机数） |
| `axk_freertos_heap.c` | FreeRTOS 堆统计接口到 mm 组件的映射 |
| `axk_hal_key_bl616cl.c` | BOOT 按键契约（GPIO36，按下为高电平） |
| `axk_factory_ota_bl616cl.c` | 恢复出厂固件下载与启动槽提交 |
| `axk_log_color.c` | 控制台调试日志按关键字着色 |
| `axk_log_redact.c` | 屏蔽 macsw 会话密钥日志（`--wrap=mm_sec_keydump`） |

HAL 接口定义见 `app/hal/api/`。
