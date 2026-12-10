# modules/ — 可插拔协议模块

产品专属协议，通过统一的 `axk_module_t` 描述符注册，编译期按板配置裁剪：

- `modules/mcp/` — UART-MCP 协议（含 MCP Text 输出通道）
- `modules/at/` — AT 命令集（命令注册表）

规则：只订阅 `app` 暴露的事件接口，不修改 `app` 源码。
