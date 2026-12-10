# components/ — 共享组件

平台无关的三方库与外设协议：

- `components/opus/` — Opus 编解码
- `components/vb6824/` — VB6824 语音芯片协议层（桥接源码）

每个组件目录含 `bouffalo.mk`（SDK 组件构建描述），由芯片构建胶水注册。
