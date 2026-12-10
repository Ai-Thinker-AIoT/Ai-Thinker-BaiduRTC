<div align="center">

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/assets/logo-aipi-dark.png">
  <img src="docs/assets/logo-aipi-light.png" alt="AiPi" height="72">
</picture>

<strong>An open-source project by <a href="https://www.ai-thinker.com/">Ai-Thinker</a></strong>

# Ai-Thinker-BaiduRTC

**Baidu RTC voice firmware for Ai-Thinker AI-WB2 series and AI-M64 series modules**

[![License](https://img.shields.io/badge/license-MIT-green?style=for-the-badge)](LICENSE) [![Release](https://img.shields.io/badge/release-v1.2.0-blue?style=for-the-badge)](https://github.com/Ai-Thinker-AIoT/Ai-Thinker-BaiduRTC/releases) [![Docs](https://img.shields.io/badge/docs-development--setup-informational?style=for-the-badge)](docs/development-setup.md)

[Quick Start](#quick-start) · [Architecture](#architecture) · [Modules](#supported-modules) · [Documentation](docs/development-setup.md) · [Contributing](CONTRIBUTING.md) · [简体中文](README.zh.md)

</div>

---

Ai-Thinker-BaiduRTC is a Baidu RTC voice firmware for Ai-Thinker Wi-Fi modules. It supports wake-word interaction, cloud conversation, offline commands, provisioning and OTA for the AI-WB2 and AI-M64 module series.

## Features

- Wake word, cloud ASR, Baidu RTC conversation and TTS playback
- Offline voice commands, device actions and MCP dispatch
- BLE provisioning for AI-WB2; web provisioning for AI-M64
- Network OTA, voice module OTA and factory reset
- Shared application and core code for both module series
- Architecture checks, host unit tests and public comment scanning

## Supported Modules

| Module series | Models | Voice chip | Provisioning |
|---|---|---|---|
| AI-WB2 | AI-WB2 series | VB6824 | BLE |
| AI-M64 | Ai-M64P-32S, Ai-M64L-32S, Ai-M64L-12F | VB7014 | Web |

Product documentation: [AI-WB2](https://docs.ai-thinker.com/en/wb2/) · [AI-M64](https://docs.ai-thinker.com/en/ai_m64/)

## Architecture

```text
┌─────────────────────────────────────────────────────┐
│ app/ modules/ features/                             │
│ Application flow, MCP/AT, optional features         │
├─────────────────────────────────────────────────────┤
│ core/                                               │
│ RTC protocol, audio pipeline, PAL contracts,        │
│ WebSocket client                                    │
├─────────────────────────────────────────────────────┤
│ chips/<target>/ + core/port/<target>/               │
│ Board support, HAL, reference configuration, build  │
├─────────────────────────────────────────────────────┤
│ lib/                                                │
│ Libraries required for a complete firmware image    │
└─────────────────────────────────────────────────────┘
```

- `app/`, `modules/` and `features/` depend only on `core/` and `app/hal/api/`.
- `chips/<target>/` and `core/port/<target>/` are the only layers that include vendor SDK headers.
- `lib/` contains the libraries required to build a complete image for each module series.

## Quick Start

### 1. Get the source

```sh
git clone https://github.com/Ai-Thinker-AIoT/Ai-Thinker-BaiduRTC.git
cd Ai-Thinker-BaiduRTC
git submodule update --init vendor/bouffalo_sdk
```

### 2. Build

```sh
# AI-M64 (default)
make

# AI-WB2
make CHIP=bl602
```

Build output:

```text
chips/bl616cl/build/build/build_out/axk_bl616cl.bin
chips/bl602/build/build_out/axk.bin
```

### 3. Flash

```sh
# AI-M64
make flash p=/dev/ttyACM0

# AI-WB2
make CHIP=bl602 flash p=/dev/ttyACM0
```

Close other programs that use the serial port before flashing. See the [development guide](docs/development-setup.md) for serial settings and reset steps.

## Repository Layout

| Directory | Contents |
|---|---|
| `core/` | Portable core: RTC protocol, audio pipeline, PAL contracts, WebSocket |
| `app/` | Module-independent application flow: boot, provisioning, OTA, RTC session |
| `modules/` | MCP and AT protocol modules |
| `features/` | Optional features selected by module configuration |
| `components/` | Public shared components (Opus) |
| `chips/` | Board support, SDK patches, HAL, reference configuration and build glue |
| `lib/` | Libraries required for a complete firmware image |
| `docs/` | Development setup documentation |
| `tests/` | Host-side tests |
| `tools/` | Architecture checks, OTA packaging and comment scanning |

## Documentation

- [Development setup](docs/development-setup.md)
- [HAL API headers](app/hal/api/)
- [Contributing](CONTRIBUTING.md)
- [Changelog](CHANGELOG.md)

## License

The public source is licensed under [MIT](LICENSE). Contributions require a DCO `Signed-off-by`; see [CONTRIBUTING.md](CONTRIBUTING.md).
