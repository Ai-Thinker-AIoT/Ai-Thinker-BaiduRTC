<div align="center">

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/assets/logo-aipi-dark.png">
  <img src="docs/assets/logo-aipi-light.png" alt="AiPi" height="72">
</picture>

<strong>由 <a href="https://www.ai-thinker.com/">安信可科技</a> 开源</strong>

# Ai-Thinker-BaiduRTC

**面向安信可 AI-WB2系列 与 AI-M64系列 模组的百度 RTC 语音固件**

[![License](https://img.shields.io/badge/license-MIT-green?style=for-the-badge)](LICENSE) [![Release](https://img.shields.io/badge/release-v1.2.0-blue?style=for-the-badge)](https://github.com/Ai-Thinker-AIoT/Ai-Thinker-BaiduRTC/releases) [![Docs](https://img.shields.io/badge/docs-development--setup-informational?style=for-the-badge)](docs/development-setup.zh.md)

[快速开始](#快速开始) · [架构](#架构) · [支持模组](#支持模组) · [开发文档](docs/development-setup.zh.md) · [贡献指南](CONTRIBUTING.md) · [English](README.md)

</div>

---

Ai-Thinker-BaiduRTC 是运行在安信可 Wi-Fi 模组上的百度 RTC 语音固件，支持唤醒、云端对话、离线命令、配网和 OTA，覆盖 AI-WB2 与 AI-M64 两个模组系列。


## 功能

- 唤醒词、云端 ASR、百度 RTC 对话和 TTS 播放
- 离线语音命令、设备动作和 MCP 下发
- AI-WB2 支持 BLE 配网 ；AI-M64 使用网页配网
- 联网 OTA、语音模组 OTA、恢复出厂
- 两个模组系列共用一套应用与核心代码
- 架构自检、主机单元测试和公开注释扫描

## 支持模组

| 模组系列 | 型号 | 语音芯片 | 配网方式 |
|---|---|---|---|
| AI-WB2 | AI-WB2 系列 | VB6824 | BLE |
| AI-M64 | Ai-M64P-32S、Ai-M64L-32S、Ai-M64L-12F | VB7014 | 网页配网 |

产品文档：[AI-WB2](https://docs.ai-thinker.com/wb2/) · [AI-M64](https://docs.ai-thinker.com/ai_m64/)

## 架构

```text
┌─────────────────────────────────────────────────────┐
│ app/ modules/ features/                             │
│ 业务编排、MCP/AT、可选功能                           │
├─────────────────────────────────────────────────────┤
│ core/                                               │
│ RTC 协议、音频管道、PAL 契约、WebSocket 客户端       │
├─────────────────────────────────────────────────────┤
│ chips/<target>/ + core/port/<target>/               │
│ 板级支持、HAL、参考配置、构建胶水                     │
├─────────────────────────────────────────────────────┤
│ lib/                                                │
│ 完整固件构建所需的库                                 │
└─────────────────────────────────────────────────────┘
```

- `app/`、`modules/`、`features/` 只依赖 `core/` 和 `app/hal/api/`。
- `chips/<target>/` 与 `core/port/<target>/` 是唯一允许 include 芯片 SDK 头的层。
- `lib/` 包含各模组系列构建完整镜像所需的库。

## 快速开始

### 1. 获取源码

```sh
git clone https://github.com/Ai-Thinker-AIoT/Ai-Thinker-BaiduRTC.git
cd Ai-Thinker-BaiduRTC
git submodule update --init vendor/bouffalo_sdk
```

### 2. 构建

```sh
# AI-M64（默认）
make

# AI-WB2
make CHIP=bl602
```

构建产物：

```text
chips/bl616cl/build/build/build_out/axk_bl616cl.bin
chips/bl602/build/build_out/axk.bin
```

### 3. 烧录

```sh
# AI-M64
make flash p=/dev/ttyACM0

# AI-WB2
make CHIP=bl602 flash p=/dev/ttyACM0
```

烧录前关闭其他占用串口的程序；串口参数和复位步骤见[开发文档](docs/development-setup.md)。

## 目录结构

| 目录 | 内容 |
|---|---|
| `core/` | 可移植核心：RTC 协议、音频管道、PAL 契约、WebSocket |
| `app/` | 模组无关业务：启动、配网、OTA、RTC 会话 |
| `modules/` | MCP、AT 协议模块 |
| `features/` | 按模组配置启用的可选功能 |
| `components/` | 公开共享组件（Opus） |
| `chips/` | 板级支持、SDK 补丁、HAL、参考配置和构建胶水 |
| `lib/` | 完整固件构建所需的库 |
| `docs/` | 开发环境文档 |
| `tests/` | 主机端测试 |
| `tools/` | 架构自检、OTA 打包、注释扫描等工具 |

## 文档

- [开发环境搭建](docs/development-setup.zh.md)
- [HAL 接口头文件](app/hal/api/)
- [贡献指南](CONTRIBUTING.md)
- [变更记录](CHANGELOG.md)

## 许可证

公开源码使用 [MIT](LICENSE)。提交代码需要 DCO `Signed-off-by`，详见 [CONTRIBUTING.md](CONTRIBUTING.md)。
