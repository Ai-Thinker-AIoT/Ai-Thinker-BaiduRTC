## @file      CMakeLists.txt
## @brief     vb6824 组件（语音协议库 + 主控 UART 桥接）的 CMake 描述。
## @note      头文件在组件根目录，
##            协议层实现随芯片重建，当前阶段只接入 UART 桥接源码。
##            BL616CL 的语音 HAL 契约实现位于 chips/bl616cl/hal/axk_hal_voice_7014.c；
##            BL602 仍由 bouffalo.mk 编译本目录的 axk_hal_voice_vb6824.c。

if(NOT AXK_USE_PREBUILT)
    sdk_generate_library(vb6824)
    sdk_add_include_directories(.)
    sdk_library_add_sources(vb6824_uart.c)
endif()
