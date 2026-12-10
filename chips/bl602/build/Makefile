#
# BL602 芯片构建胶水（bl_iot_sdk 组件制）。
# 本文件是"芯片 SDK 构建方式"的唯一封装点：组件清单 / 补丁 / 链接 / 产品宏。
# 由仓库顶层 Makefile 以 `make CHIP=bl602` 调用，不要直接运行。
#

PROJECT_NAME := axk
PROJECT_PATH := $(abspath .)
PROJECT_BOARD := evb
export PROJECT_PATH PROJECT_BOARD

-include ./proj_config.mk

ifeq ($(origin BL60X_SDK_PATH), undefined)
BL60X_SDK_PATH ?= $(abspath ../sdk)
endif

# 芯片参考配置（唯一事实源）：AXK_MODULES / AXK_FEATURES / AXK_ROLE
AXK_CHIP := bl602
export AXK_CHIP

-include $(PROJECT_PATH)/../config/axk_chip.mk

ifeq ($(AXK_ROLE),)
$(error [BUILD] chips/bl602/config/axk_chip.mk 未提供 AXK_ROLE（角色语音选择）)
endif

# 产品宏：角色语音 / 百度 RTC 功能开关
CPPFLAGS += -DROLE_$(AXK_ROLE)
ifeq ($(CONFIG_BAIDU_RTC_ENABLE),1)
CPPFLAGS += -DBAIDU_RTC_ENABLE -DAXK_USE_METHOD_2=1 -DAXK_RTOS_TYPE=AXK_RTOS_FREERTOS
endif

# 固件版本唯一来源：config/axk_rtc_cfg.h 的 FW_VERSION。
# 构建只读取它用于日志，不向编译注入版本宏；普通构建直接 make。
SOURCE_FW_VERSION := $(shell sed -n 's/^#define FW_VERSION "\([0-9][0-9]*\.[0-9][0-9]*\)".*/\1/p' $(CURDIR)/../config/axk_rtc_cfg.h | head -1)
ifeq ($(SOURCE_FW_VERSION),)
$(error 读不到 config/axk_rtc_cfg.h 的 FW_VERSION)
endif
$(info [BUILD] FW_VERSION=$(SOURCE_FW_VERSION)（config/axk_rtc_cfg.h）)

BLECONTROLLER_LIBS := std m0s1 m0s1s
BLECONTROLLER_LIB_DEFAULT := std
BLECONTROLLER_LIB_PREFIX := blecontroller_602_

ifeq ($(CONFIG_BLECONTROLLER_LIB),all)
COMPONENTS_BLECONTROLLER := $(addprefix $(BLECONTROLLER_LIB_PREFIX), $(BLECONTROLLER_LIBS))
else
ifeq ($(findstring $(CONFIG_BLECONTROLLER_LIB), $(BLECONTROLLER_LIBS)),)
COMPONENTS_BLECONTROLLER := $(addprefix $(BLECONTROLLER_LIB_PREFIX), $(BLECONTROLLER_LIB_DEFAULT))
else
COMPONENTS_BLECONTROLLER := $(addprefix $(BLECONTROLLER_LIB_PREFIX), $(CONFIG_BLECONTROLLER_LIB))
endif
endif

ifeq ($(CONFIG_BT_TL),1)
COMPONENTS_BLE := $(COMPONENTS_BLECONTROLLER)
else
COMPONENTS_BLE := $(COMPONENTS_BLECONTROLLER) blestack
endif

COMPONENTS_NETWORK := sntp dns_server
COMPONENTS_BLSYS   := bltime blfdt blmtd blota bloop loopadc looprt loopset
COMPONENTS_VFS     := romfs

INCLUDE_COMPONENTS += freertos_riscv_ram bl602 bl602_std newlibc wifi blcrypto_suite wifi_manager wpa_supplicant bl_os_adapter wifi_hosal hosal lwip lwip_dhcpd mbedtls_lts vfs yloop utils cli aws-iot httpc netutils blog blog_testc
INCLUDE_COMPONENTS += easyflash4 coredump rfparam_adapter_tmp cjson
INCLUDE_COMPONENTS += $(COMPONENTS_NETWORK) $(COMPONENTS_BLSYS) $(COMPONENTS_VFS)

ifeq ($(CONFIG_BT),1)
INCLUDE_COMPONENTS += $(COMPONENTS_BLE)
endif

# 工程胶水组件（预编译库链接等） + axk 分层组件：
# core / app / 可插拔模块（按板裁剪）/ 共享组件 / 芯片 HAL / 板
INCLUDE_COMPONENTS += $(PROJECT_NAME) core app $(AXK_MODULES) opus vb6824 hal config
EXTRA_COMPONENT_DIRS += $(PROJECT_PATH)/../../../core
EXTRA_COMPONENT_DIRS += $(PROJECT_PATH)/../../../app
EXTRA_COMPONENT_DIRS += $(PROJECT_PATH)/../../../modules
EXTRA_COMPONENT_DIRS += $(PROJECT_PATH)/../../../components
EXTRA_COMPONENT_DIRS += $(PROJECT_PATH)/../../../chips/bl602/hal
EXTRA_COMPONENT_DIRS += $(PROJECT_PATH)/../config

# AXK_USE_PREBUILT=1：链接 lib/bl602/*.a；=0：使用本地入口桩构建。
AXK_USE_PREBUILT ?= 1
export AXK_USE_PREBUILT
ifeq ($(AXK_USE_PREBUILT),1)
CPPFLAGS += -DAXK_USE_PRIVATE_LIBS
else
CPPFLAGS += -DAXK_OPEN_CORE_BUILD
INCLUDE_COMPONENTS += open_core
endif

# 构建前自动应用 SDK 补丁（幂等）。
# 挂在 all_binaries 上保证顺序：若挂在 all 上，-j 会并行执行
# apply-patches 与 all_binaries，工具链授权未完成即开始编译。
all_binaries: apply-patches

.PHONY: apply-patches
apply-patches:
	@bash ../apply-patches.sh

include $(BL60X_SDK_PATH)/make_scripts_riscv/project.mk
