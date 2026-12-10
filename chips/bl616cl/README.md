# chips/bl616cl/ — BL616CL 芯片层

芯片层目录，结构与 `chips/README.md` 一致。芯片能力：

| 项目 | 内容 |
|---|---|
| SDK 位置 | 仓库根 `vendor/bouffalo_sdk/`（多芯片共用） |
| 构建体系 | Kconfig + CMake（`CMakeLists.txt`） |
| 工具链 | T-Head GCC（`riscv64-unknown-elf-gcc`） |
| 内核 | T-Head E907，机器参数 `rv32imafc_xtheade`／`ilp32f` |
| 控制台 | UART0，GPIO34(TX) / GPIO35(RX)，115200 8N1 |
| 语音模组串口 | UART1，接 7014，2 Mbps |
| 无线 | Wi-Fi 6 与蓝牙控制器，均以厂商预编译库提供 |
| 下载模式 | GPIO36（Bootstrap）上电拉高 |

目录职责：

| 目录 | 内容 |
|---|---|
| `7014_update/` | 7014 串口 OTA 包与当前版本清单 |
| `build/` | 构建胶水：SDK 工程文件 + 顶层命令契约的实现 |
| `config/` | 参考配置：模块/角色/硬件信号/产品参数/语音资源 |
| `hal/` | `axk_hal_*` 的 BL616CL 实现 |
| `lib/` | 该芯片的接口声明头 |
| `net_ota/` | 联网 OTA 产物目录（构建生成） |
| `patches/` | 适配共享 SDK 的补丁（`vendor/bouffalo_sdk` 为共用 SDK，改动需保持芯片无关） |
| `tools/` | 芯片侧辅助脚本（GPIO 扫描、boot2 校验） |

当前模组：Ai-M64P-32S。

HAL 接口定义见 `app/hal/api/`。
