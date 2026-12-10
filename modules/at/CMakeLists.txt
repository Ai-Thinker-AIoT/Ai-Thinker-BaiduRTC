## @file      CMakeLists.txt
## @brief     at 可插拔模块（AT 命令集）的 CMake 描述。
## @note      编译期按芯片参考配置裁剪：config/axk_chip.mk 的 AXK_MODULES
##            未包含 at 时，芯片构建胶水不注册本组件。

sdk_generate_library(axk_module_at)

sdk_add_include_directories(.)

sdk_library_add_sources(at.c)
