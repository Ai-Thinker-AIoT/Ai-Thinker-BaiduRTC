## @file      CMakeLists.txt
## @brief     app 层（芯片无关业务）的 CMake 组件描述。
## @note      源目录为 common / rtc /
##            provisioning / ota，各子目录互为 include root。

sdk_generate_library(axk_app)

sdk_add_include_directories(.)
sdk_add_include_directories(common)
sdk_add_include_directories(hal/api)
sdk_add_include_directories(sensors)
sdk_add_include_directories(rtc)
sdk_add_include_directories(provisioning)
sdk_add_include_directories(provisioning/webprov)
sdk_add_include_directories(ota)

sdk_library_add_sources(
    common/app_main.c
    common/axk_event.c
    common/axk_module.c
    common/kv.c
    common/ringbuff.c
    sensors/axk_sensor_cache.c
)

sdk_library_add_sources(
    ota/ota.c
)

sdk_library_add_sources(
    provisioning/axk_wifi_fsm.c
    provisioning/axk_wifi_link.c
    provisioning/prov_entry.c
)

if(NOT AXK_USE_PREBUILT)
    sdk_library_add_sources(
        provisioning/webprov/webprov.c
        provisioning/webprov/webprov_http.c
        provisioning/webprov/webprov_page.c
    )
endif()

# BLUFI 配网仅在芯片启用蓝牙协议栈时编入；616CL 以网页配网为唯一入口
if(CONFIG_BLUETOOTH)
    sdk_library_add_sources(
        provisioning/blufi_main.c
        provisioning/blufi_protocol.c
        provisioning/blufi_security.c
    )
endif()

if(NOT AXK_USE_PREBUILT)
    sdk_library_add_sources(
        rtc/asr.c
        rtc/axk_voice_action.c
        rtc/axk_voice_cmd.c
        rtc/axk_voice_pipeline.c
        rtc/crypto.c
        rtc/hw.c
        rtc/rtc_main.c
    )
endif()
