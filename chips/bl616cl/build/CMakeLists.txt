cmake_minimum_required(VERSION 3.15)

find_package(bouffalo_sdk REQUIRED HINTS $ENV{BL_SDK_BASE})

if(NOT DEFINED AXK_USE_PREBUILT)
    set(AXK_USE_PREBUILT ON)
endif()

# 链接期关闭 LTO：SDK 在 sdk_intf_lib 上无条件附加 -flto，而预编译库
# components/wireless/macsw/lib/libmacsw_bl616cl.a 内含 LTO 段，Windows 版
# T-Head 工具链的 lto1 读取该段时报 internal compiler error
# （original not compressed with zstd）。本工程编译期本就未启用 LTO
# （CONFIG_GCC_COMPILE_LTO=n），故链接期改用 -fno-lto 与之一致。
# 仅对链接期生效，不影响其他平台的编译选项。
get_target_property(_axk_iface_link_opts sdk_intf_lib INTERFACE_LINK_OPTIONS)
list(REMOVE_ITEM _axk_iface_link_opts -flto)
list(APPEND _axk_iface_link_opts -fno-lto)

# 段边界别名：业务层为打印内存占用引用了 __bss_start/__bss_end/_data_run/
# _data_run_end。本 SDK 的链接脚本按 __<段名>_start__/__<段名>_end__ 命名，
# 这里在链接期建立等价别名，使业务代码无需按芯片改写。
list(APPEND _axk_iface_link_opts
    -Wl,--defsym=__bss_start=__ram_bss_start__
    -Wl,--defsym=__bss_end=__ram_bss_end__
    -Wl,--defsym=_data_run=__ram_data_start__
    -Wl,--defsym=_data_run_end=__ram_data_end__)

# ABI 契约符号锚点：语音协议层以预编译库形态交付时按名字引用这些符号，若无人
# 引用会被按段回收。这里显式声明为未定义引用，使符号与实现保留在镜像中。
foreach(axk_abi_sym
        set_sys_voic_index uart_send_data uart_ota_send_data uart_set_baudrate
        aiio_ring_buff_flush aiio_ring_buff_init aiio_ring_buff_push_data
        aiio_ring_buff_pop_data aiio_ring_buff_get_size
        ef_set_str ef_get_str ef_set_u8 ef_get_u8
        ota_running audio_enable g_wifi_sta_is_connected version_info printf_enble
        vb6824_set_volume read_vb6824_data_task read_vb6824_data_task_handle
        at_ring_buff_s)
    list(APPEND _axk_iface_link_opts -Wl,-u,${axk_abi_sym})
endforeach()

# 产品日志不输出 WiFi 会话密钥：预编译 macsw 库会在连接后自动调用
# mm_sec_keydump() 打印 Keyram 中的 128 位密钥与 BSSID。链接期把该符号
# 重定向到本工程空实现，避免密钥进入调试日志。
list(APPEND _axk_iface_link_opts -Wl,--wrap=mm_sec_keydump)

set_target_properties(sdk_intf_lib PROPERTIES
    INTERFACE_LINK_OPTIONS "${_axk_iface_link_opts}")

# 语音协议层库（ABI：vb6824_* / aiio_ring_buff_* / at_ring_buff_s 等）。
# 归档文件列在链接库序列中，链接器按被引用符号拉取成员。
# 默认使用本芯片目录重建的库；置 AXK_VB6824_PREBUILT=ON 时改用厂商预编译库
# （chips/bl602/lib），仅用于对照测试，不属于发布构建。
if(AXK_USE_PREBUILT)
    target_link_libraries(sdk_intf_lib INTERFACE
        "-Wl,--whole-archive"
        ${CMAKE_CURRENT_SOURCE_DIR}/../../../lib/bl616cl/libaxk_private.a
        "-Wl,--no-whole-archive"
        ${CMAKE_CURRENT_SOURCE_DIR}/../../../lib/bl616cl/libaxk_vb6824.a
        ${CMAKE_CURRENT_SOURCE_DIR}/../../../lib/bl616cl/libchip_bind.a)
elseif(AXK_VB6824_PREBUILT)
    target_link_libraries(sdk_intf_lib INTERFACE
        ${CMAKE_CURRENT_SOURCE_DIR}/../../../chips/bl602/lib/libaxk_vb6824.a)
else()
    target_link_libraries(sdk_intf_lib INTERFACE
        ${CMAKE_CURRENT_SOURCE_DIR}/../lib/libaxk_vb6824.a)
endif()

# 芯片参考配置目录：FreeRTOSConfig.h 与 axk_hw_cfg.h 的唯一存放处
sdk_add_include_directories(${CMAKE_CURRENT_SOURCE_DIR}/../config)

# 平台接口声明
sdk_add_include_directories(${CMAKE_CURRENT_SOURCE_DIR}/../lib/include)

# 语音模块本地升级链路的接口声明
sdk_add_include_directories(${CMAKE_CURRENT_SOURCE_DIR}/../config/vb6824_ota)

# 工程内共享头文件目录：HAL 契约（app/hal/api）由各层与共享组件共同引用
sdk_add_include_directories(${CMAKE_CURRENT_SOURCE_DIR}/../../../app/hal/api)

# lwIP 选项来源：启用无线协议栈时，改用 Wi-Fi 6 适配层的配置（由本芯片目录的
# lwipopts_user.h 补齐缺失宏后转发）；未启用时使用 SDK 提供的通用用户配置
# （两份 lwipopts.h 所在目录均未随 lwIP 组件导出，需在此显式补充）
if(CONFIG_WIFI6)
    sdk_add_include_directories(${CMAKE_CURRENT_SOURCE_DIR}/../config/wifi)
else()
    sdk_add_include_directories($ENV{BL_SDK_BASE}/components/net/lwip/lwip/lwip-port/config)
endif()

# 平台宏：业务层所需的方法学标识与 RTOS 类型
add_compile_definitions(AXK_USE_METHOD_2=1 AXK_RTOS_TYPE=AXK_RTOS_FREERTOS)
add_compile_definitions(AXK_UNIFIED_CMD_ENABLE=1)

# 芯片参考配置（唯一事实源）：模块清单与角色语音选择取自 config/axk_chip.mk，
# 构建脚本只读该文件，新增模块或角色不必在构建脚本里重复登记
file(STRINGS ${CMAKE_CURRENT_SOURCE_DIR}/../config/axk_chip.mk AXK_CHIP_MK)
foreach(line ${AXK_CHIP_MK})
    if(line MATCHES "^AXK_MODULES[ \t]*:=[ \t]*(.*)$")
        set(AXK_MODULES "${CMAKE_MATCH_1}")
    elseif(line MATCHES "^AXK_ROLE[ \t]*:=[ \t]*(.*)$")
        set(AXK_ROLE "${CMAKE_MATCH_1}")
    endif()
endforeach()
string(STRIP "${AXK_MODULES}" AXK_MODULES)
string(STRIP "${AXK_ROLE}" AXK_ROLE)
separate_arguments(AXK_MODULE_LIST UNIX_COMMAND "${AXK_MODULES}")

if(AXK_ROLE)
    add_compile_definitions(ROLE_${AXK_ROLE})
endif()
add_compile_definitions(BAIDU_RTC_ENABLE)

# mm 组件默认关闭空闲水位跟踪；FreeRTOS 的 xPortGetMinimumEverFreeHeapSize()
# 由 chips/bl616cl/hal/axk_freertos_heap.c 映射到 kmin_free_size()，故必须打开
# 该开关。写在 SDK 接口目标上可同时作用于 libmm 与本工程库，避免两侧条件不一致。
sdk_add_compile_definitions(CONFIG_MM_ENABLE_MIN_FREE_TRACKING=1)

# 固件版本由 chips/bl616cl/config/axk_rtc_cfg.h 的 FW_VERSION 提供，
# 编译直接包含该头文件，构建不再注入版本宏。
add_compile_definitions(AXK_WEBPROV_DEVICE_NAME="AiPi-PalChatV3")

# 板级差异：AXK_BOARD=m64l 时选择 M64L 模块的板载状态灯（GPIO21）与型号字符串
if(AXK_BOARD_M64L)
    add_compile_definitions(AXK_BOARD_M64L)
endif()

# 工程内各层组件（core 等）必须在 project() 之前注册，才能被链接进固件
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../../../core ${CMAKE_CURRENT_BINARY_DIR}/core)
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../../../components/opus ${CMAKE_CURRENT_BINARY_DIR}/opus)
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../../../components/vb6824 ${CMAKE_CURRENT_BINARY_DIR}/vb6824)
if(AXK_USE_PREBUILT)
    add_compile_definitions(AXK_USE_PRIVATE_LIBS)
endif()
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../../../app ${CMAKE_CURRENT_BINARY_DIR}/app)
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../config ${CMAKE_CURRENT_BINARY_DIR}/config)
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../hal ${CMAKE_CURRENT_BINARY_DIR}/hal)

# 可插拔协议模块：按芯片参考配置的 AXK_MODULES 注册
foreach(axk_mod ${AXK_MODULE_LIST})
    add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../../../modules/${axk_mod}
                     ${CMAKE_CURRENT_BINARY_DIR}/module_${axk_mod})
endforeach()

# 启动入口：预编译库提供正式入口；没有预编译库时使用本地入口桩。
if(AXK_USE_PREBUILT)
    sdk_set_main_file(${CMAKE_CURRENT_SOURCE_DIR}/../../../app/open_core/axk_main_stub.c)
else()
    add_compile_definitions(AXK_OPEN_CORE_BUILD)
    sdk_set_main_file(${CMAKE_CURRENT_SOURCE_DIR}/../../../app/open_core/axk_main_stub.c)
endif()
sdk_add_include_directories(${CMAKE_CURRENT_SOURCE_DIR})

project(axk)
