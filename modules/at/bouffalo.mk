## @file      bouffalo.mk
## @brief     at 可插拔模块组件（AT 命令集）
## @note      编译期按板裁剪：板配置 AXK_MODULES 未含 at 时，芯片构建胶水不注册本组件。

COMPONENT_ADD_INCLUDEDIRS := .

COMPONENT_SRCDIRS := .
