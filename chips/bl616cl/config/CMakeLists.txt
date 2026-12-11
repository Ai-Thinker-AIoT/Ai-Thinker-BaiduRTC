## @file      CMakeLists.txt
## @brief     BL616CL 参考配置组件的 CMake 描述。
## @note      产品参数头文件与参考初始化实现（语音表注入、状态指示、设备校验）
##            集中在本目录。

sdk_generate_library(axk_config_bl616cl)

sdk_add_include_directories(.)

sdk_library_add_sources(
    axk_chip.c
    led.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../../../app/sensors/axk_sht30.c
)
