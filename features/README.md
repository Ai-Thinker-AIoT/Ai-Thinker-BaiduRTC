# features/ — 可选扩展功能

当前仓库尚未启用可选扩展功能；以下为约定结构，按需建立 `features/<name>/`。

面向更高性能芯片的可选扩展能力（如屏幕显示、视觉识别），
不改变核心会话链路。每个功能按层拆分：

- `features/<name>/app/` — 功能业务（订阅事件总线）
- `features/<name>/hal/api/` — 接口扩展（如 axk_hal_display.h）
- `features/<name>/chips/<chip>/` — 芯片驱动实现
- `features/<name>/chips/<chip>/config/` — 接线（并入芯片参考配置）

按芯片参考配置 `AXK_FEATURES` 编译期启用（未选中则源码不参与编译）。
