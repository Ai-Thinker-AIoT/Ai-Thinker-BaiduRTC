## @file      CMakeLists.txt
## @brief     core 层（可移植核心库）的 CMake 组件描述。
## @note      源目录为 src + port/<chip>，
##            芯片差异只出现在 core/port/<chip>/ 内，业务代码不感知芯片。

sdk_generate_library(core)

sdk_add_include_directories(api)
sdk_add_include_directories(pal/api)
sdk_add_include_directories(internal)
sdk_add_include_directories(${CMAKE_CURRENT_SOURCE_DIR}/../app/sensors)

sdk_library_add_sources(
    src/axk_at_ringbuff.c
    src/axk_crypto_util.c
    src/axk_rtc_audio.c
    src/axk_rtc_client.c
    src/axk_rtc_protocol.c
    src/axk_rtc_volume.c
    src/axk_utf8.c
    src/axk_websocket_client.c
    src/axk_ws_common.c
)

sdk_library_add_sources(
    port/${CHIP}/axk_pal_battery.c
    port/${CHIP}/axk_pal_crypto.c
    port/${CHIP}/axk_pal_diag.c
    port/${CHIP}/axk_pal_gpio.c
    port/${CHIP}/axk_pal_log.c
    port/${CHIP}/axk_pal_net.c
    port/${CHIP}/axk_pal_storage.c
    port/${CHIP}/axk_pal_task.c
    port/${CHIP}/axk_pal_wdt.c
    port/${CHIP}/axk_pal_wifi.c
)
