# chips/ — 芯片层

每个芯片一个目录，与 `core/port/<chip>/` 同为允许 include 芯片 SDK 头的层：

```
chips/<chip>/
├── sdk/            # 单芯片 SDK（多芯片共用 SDK 放仓库根 vendor/ 下）
├── patches/        # SDK 补丁（按芯片用对应脚本应用）
├── hal/            # axk_hal_* 实现
├── build/          # 构建胶水（芯片 SDK 构建方式封装点）
└── config/         # 参考配置（模块/角色/硬件信号/产品参数/语音资源）
```

支持的芯片：`bl602/`、`bl616cl/`。BL616CL 使用 Kconfig + CMake 构建，SDK 取自
仓库根 `vendor/bouffalo_sdk`。核心库 PAL 实现位于 `core/port/<chip>/`。

## 模组层

同一芯片用于不同模组时，模组差异（引脚映射、射频参数、低功耗档位、板上外设
装配）放在该芯片的参考配置（`chips/<chip>/config/`）与板级配置中。
`chips/<chip>/modules/<module>/` 是预留的模组档案结构，当前仓库未使用。

BL616CL 当前模组为 Ai-M64P-32S，引脚配置在 `config/axk_hw_cfg.h`。

## vendor/ — 多芯片共用 SDK

同时支持多颗芯片的 SDK 以 submodule 固定在仓库根 `vendor/<sdk>/`，版本由 submodule 指针锁定。
例如 `vendor/bouffalo_sdk` 内含 bl602/bl616/bl616cl/bl618dg/bl702/bl702l 多套芯片支持，
新增同族芯片只需增加 `chips/<chip>/`，无需复制 SDK。

`chips/<chip>/patches/` 的作用对象按芯片不同：BL602 的补丁作用于
`chips/bl602/sdk/` 这一芯片专属副本；BL616CL 的补丁作用于共享的
`vendor/bouffalo_sdk`，改动须保持与芯片无关，或按芯片条件化，避免影响
使用同一 SDK 的其它芯片。
