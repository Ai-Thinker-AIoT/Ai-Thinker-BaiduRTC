## @file      CMakeLists.txt
## @brief     BL616CL 芯片适配层（HAL 契约实现与 ABI 符号）的 CMake 描述。

sdk_generate_library(axk_hal_bl616cl)

sdk_add_include_directories(.)

sdk_library_add_sources(axk_abi_compat.c)
if(CONFIG_BLUETOOTH)
    sdk_library_add_sources(axk_hal_ble_bl616cl.c)
endif()
sdk_library_add_sources(axk_hal_boot_bl616cl.c)
sdk_library_add_sources(axk_hal_key_bl616cl.c)
sdk_library_add_sources(axk_hal_flash_bl616cl.c)
sdk_library_add_sources(axk_hal_random_bl616cl.c)
sdk_library_add_sources(axk_hal_uart_bl616cl.c)
sdk_library_add_sources(axk_hal_i2c_bl616cl.c)
sdk_library_add_sources(axk_http_ota.c)
sdk_library_add_sources(axk_factory_ota_bl616cl.c)
if(NOT AXK_USE_PREBUILT)
    sdk_library_add_sources(axk_voice7014.c)
    sdk_library_add_sources(axk_hal_voice_7014.c)
    sdk_library_add_sources(axk_7014_ota_glue.c)
endif()
sdk_library_add_sources(axk_hal_wifi_bl616cl.c)
sdk_library_add_sources(axk_cli_compat.c)
sdk_library_add_sources(axk_log_color.c)
sdk_library_add_sources(axk_log_redact.c)
sdk_library_add_sources(axk_freertos_heap.c)

# BLE 控制器端口层：SDK 的蓝牙组件只提供预编译控制器库，其中断绑定、时钟使能
# 与地址读取等端口函数由 btblecontroller_port 源码提供，SDK 构建不自动纳入，
# 需在启用蓝牙时随本组件编译，否则链接期缺失这些符号。
if(CONFIG_BLUETOOTH)
    sdk_library_add_sources(
        $ENV{BL_SDK_BASE}/components/wireless/bluetooth/btblecontroller/btblecontroller_port/btblecontroller_port.c
    )
endif()
