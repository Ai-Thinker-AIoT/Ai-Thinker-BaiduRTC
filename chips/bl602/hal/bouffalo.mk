## @file      bouffalo.mk
## @brief     BL602 芯片 HAL 组件（实现 app/hal/api 契约）
## @note      本层是唯一允许 include 芯片 SDK 头的层之一（另 core/port/bl602）。

# BLE 栈编译宏（blestack 头文件依赖：BFLB_BLE / CFG_CON / CONFIG_BT_* 等）
include $(BL60X_SDK_PATH)/components/network/ble/ble_common.mk

COMPONENT_ADD_INCLUDEDIRS := .
# wifi_mgmr.h 位于驱动私有目录（含同名 errno.h，不能进全局 include 路径，
# 否则污染所有组件）；仅本组件私有可见。
COMPONENT_PRIV_INCLUDEDIRS := ../sdk/components/network/wifi_manager/bl60x_wifi_driver

COMPONENT_SRCDIRS := .
