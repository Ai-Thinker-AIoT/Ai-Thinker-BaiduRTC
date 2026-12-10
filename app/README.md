# app/ — 芯片无关业务层

百度 RTC 业务的芯片无关实现：RTC 会话、系统语音、音量、OTA、
BLUFI 配网、LED/日志诊断等。协议命令集（AT/MCP）位于 `modules/`。

依赖规则：只允许依赖 `core/` 与 `app/hal/api/`，禁止 include 芯片业务 SDK 头
（RTOS/CLI/存储等平台中间件除外）。平台差异一律通过 `chips/<chip>/hal/` 实现。

子目录：

- `app/hal/api/` — 应用层 HAL 接口契约（axk_hal_*）
- `app/common/` — 启动编排、事件总线、模块注册
- `app/rtc/` — 会话/连接管理/ASR/系统语音/音量
- `app/provisioning/` — BLUFI 协议 + 配网状态机
- `app/ota/` — OTA 流程编排
