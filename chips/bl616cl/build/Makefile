#
# BL616CL 芯片构建胶水（bouffalo_sdk 的 Kconfig + CMake 体系）。
# 本文件是"芯片 SDK 构建方式"的唯一封装点：工程目录、芯片选型、工具链、烧录参数。
# 由仓库顶层 Makefile 以 `make CHIP=bl616cl` 调用，不要直接运行。
#

PROJECT_NAME := axk

# SDK 工程目录（SDK 称 demo 目录）：本目录同时充当工程目录
SDK_DEMO_PATH ?= $(abspath .)
# 多芯片共用 SDK 固定在仓库根 vendor/ 下
BL_SDK_BASE ?= $(abspath $(SDK_DEMO_PATH)/../../../vendor/bouffalo_sdk)
export BL_SDK_BASE

CHIP ?= bl616cl
BOARD ?= bl616cldk

# 工具链查找顺序：显式 AXK_TOOLCHAIN_DIR > GCC 14.3 安装路径 > 旧 Xuantie 路径 > PATH
# SDK 当前要求 GCC 14.3；旧 GCC 10.2 不支持 -Wno-error=* 选项，会直接报错。
AXK_GCC14_DIR := $(HOME)/toolchain_gcc14/riscv64-unknown-elf
AXK_GCC10_DIR := $(HOME)/toolchain_gcc_t-head_linux
AXK_TOOLCHAIN_DIR ?= $(if $(wildcard $(AXK_GCC14_DIR)/bin/riscv64-unknown-elf-gcc),$(AXK_GCC14_DIR),\
	$(if $(wildcard $(AXK_GCC10_DIR)/bin/riscv64-unknown-elf-gcc),$(AXK_GCC10_DIR),))

# Windows 版工具链的可执行文件带 .exe 后缀，两种命名都要能识别
AXK_TOOLCHAIN_EXE := $(if $(wildcard $(AXK_TOOLCHAIN_DIR)/bin/riscv64-unknown-elf-gcc.exe),.exe,)
AXK_TOOLCHAIN_GCC := $(wildcard $(AXK_TOOLCHAIN_DIR)/bin/riscv64-unknown-elf-gcc$(AXK_TOOLCHAIN_EXE))

ifneq ($(AXK_TOOLCHAIN_GCC),)
export PATH := $(AXK_TOOLCHAIN_DIR)/bin:$(PATH)
endif

# SDK 当前按 GCC 14.3 工具链构建，版本不符时提示。
# 显式目录与 PATH 中的编译器都检查。
AXK_TOOLCHAIN_CHECK := $(if $(AXK_TOOLCHAIN_GCC),$(AXK_TOOLCHAIN_GCC),riscv64-unknown-elf-gcc)
AXK_TOOLCHAIN_DESC := $(shell "$(AXK_TOOLCHAIN_CHECK)" --version 2>/dev/null)
ifneq ($(findstring 14.3,$(AXK_TOOLCHAIN_DESC)),14.3)
$(warning [AXK][BUILD] 工具链版本与 SDK 基线（GCC 14.3）不一致或未找到)
endif

# SDK 自带 cmake：后处理阶段以裸命令名调用，需保证 PATH 中可见
AXK_SDK_CMAKE_DIR := $(BL_SDK_BASE)/tools/cmake/bin
ifneq ($(wildcard $(AXK_SDK_CMAKE_DIR)/cmake),)
export PATH := $(AXK_SDK_CMAKE_DIR):$(PATH)
endif

# 串口：顶层 `make flash p=/dev/ttyACM0` 映射为 SDK 的 COMX
COMX ?= /dev/ttyACM0
ifdef p
COMX := $(p)
endif

# 固件版本唯一来源：config/axk_rtc_cfg.h 的 FW_VERSION。
# 构建只读取它用于产物命名与日志，不向编译注入版本宏；普通构建直接 make。
SOURCE_FW_VERSION := $(shell sed -n 's/^#define FW_VERSION "\([0-9][0-9]*\.[0-9][0-9]*\)".*/\1/p' $(CURDIR)/../config/axk_rtc_cfg.h | head -1)
ifeq ($(SOURCE_FW_VERSION),)
$(error 读不到 config/axk_rtc_cfg.h 的 FW_VERSION)
endif
$(info [AXK] 固件版本：$(SOURCE_FW_VERSION)（config/axk_rtc_cfg.h）)

# 板级差异：当前发布使用 M64P；AXK_BOARD=m64l 只覆盖模块板载状态灯（GPIO21）
# 与型号字符串，其余引脚由底板配置表决定。
# 显式写 OFF：CMake 缓存会保留上次的 ON，缺省构建必须把它清掉，
# 否则换回 M64P 时会静默沿用 M64L 的状态灯引脚。
AXK_USE_PREBUILT ?= 1
cmake_definition += -DAXK_USE_PREBUILT=$(AXK_USE_PREBUILT)

ifeq ($(AXK_BOARD),m64l)
cmake_definition += -DAXK_BOARD_M64L=ON
else
cmake_definition += -DAXK_BOARD_M64L=OFF
endif

# 语音协议层库来源对照开关：VB6824=prebuilt 时链接厂商预编译库（chips/bl602/lib），
# 仅用于对照测试，不属于发布构建；发布构建保持 OFF。
# 其余代码不变，用于对照重建库与预编译库的行为差异。
ifeq ($(VB6824),prebuilt)
cmake_definition += -DAXK_VB6824_PREBUILT=ON
else
cmake_definition += -DAXK_VB6824_PREBUILT=OFF
endif

include $(BL_SDK_BASE)/project.build

# 烧录配置：boot2、分区表与应用固件三段，应用固件地址取自分区表的 FW 分区。
# ISP 为 boot2 的 ISP 模式开关：置 1 时 boot2 处于 ISP 模式，模组复位后停留在
# 下载模式；置 0 时正常启动。首次烧录使用默认值 0。
ISP ?= 0
AXK_FLASH_CFG := $(abspath flash_prog_cfg.gen.ini)

# 语音模块（JL7014）串口升级包：按版本入库到 7014_update/，写入 media 分区；
# 主机上电按版本推送给 7014。版本清单见 7014_update/version.txt。
AXK_7014_UPDATE_DIR := $(abspath $(BUILD_DIR)/../../7014_update)
AXK_7014_OTA_VERSION ?= $(shell cat $(AXK_7014_UPDATE_DIR)/version.txt 2>/dev/null)
AXK_7014_BUILD_ID ?=
AXK_7014_OTA_SRC ?= $(AXK_7014_UPDATE_DIR)/7014_ota_$(AXK_7014_OTA_VERSION).bin
AXK_7014_OTA_PY  := $(abspath $(BUILD_DIR)/../../../../tools/make_7014_ota.py)
AXK_7014_OTA_PAYLOAD ?=
AXK_PTFILE      := $(abspath config/partition_cfg_4M.toml)
AXK_MEDIA_BIN   := $(abspath $(BUILD_DIR)/build_out/7014_update.bin)
AXK_MEDIA_ADDR  := $(shell awk -v want=media \
	'/^\[\[pt_entry\]\]/ { active=0; next } \
	 $$1 == "name" { gsub(/"/, "", $$3); active = ($$3 == want); next } \
	 active && $$1 == "address0" { print $$3; exit }' $(AXK_PTFILE))

# 包按版本入库；flash/whole-flash 先校验包头、长度、MD5、CRC 与 media 上限，
# 避免把坏包或旧 media 烧进整包。重新打包用
# `make CHIP=bl616cl 7014-ota AXK_7014_OTA_PAYLOAD=...`。
.PHONY: check-7014-ota 7014-ota

check-7014-ota:
	@test -n "$(AXK_7014_OTA_VERSION)" || { echo "[AXK][BUILD] 缺少 $(AXK_7014_UPDATE_DIR)/version.txt"; exit 1; }
	@test -s "$(AXK_7014_OTA_SRC)" || { echo "[AXK][BUILD] 缺少 7014 OTA 包 $(AXK_7014_OTA_SRC)"; exit 1; }
	@python3 $(AXK_7014_OTA_PY) --check-package \
		--version $(AXK_7014_OTA_VERSION) \
		$(if $(AXK_7014_BUILD_ID),--build-id $(AXK_7014_BUILD_ID),) \
		--output $(AXK_7014_OTA_SRC)

7014-ota:
	@test -n "$(AXK_7014_OTA_VERSION)" || { echo "[AXK][BUILD] 缺少 $(AXK_7014_UPDATE_DIR)/version.txt"; exit 1; }
	@test -n "$(AXK_7014_OTA_PAYLOAD)" || { echo "[AXK][BUILD] 请指定 AXK_7014_OTA_PAYLOAD=<db_update_data.bin>"; exit 1; }
	@python3 $(AXK_7014_OTA_PY) \
		--version $(AXK_7014_OTA_VERSION) \
		$(if $(AXK_7014_BUILD_ID),--build-id $(AXK_7014_BUILD_ID),) \
		--payload $(AXK_7014_OTA_PAYLOAD) --output $(AXK_7014_OTA_SRC)
	@python3 $(AXK_7014_OTA_PY) --check-package \
		--version $(AXK_7014_OTA_VERSION) \
		$(if $(AXK_7014_BUILD_ID),--build-id $(AXK_7014_BUILD_ID),) \
		--output $(AXK_7014_OTA_SRC)

# 联网 OTA 平台包：169 字节平台包头 + 当前 app.bin，与语音模块的 media 包分开。
# 版本号取固件头文件的 FW_VERSION（唯一来源）；平台侧按该版本决定是否下发。
# 只允许 X.Y，避免三段式触发 OTA 循环。
AXK_616CL_OTA_VERSION ?= $(SOURCE_FW_VERSION)
ifneq ($(shell printf '%s' '$(AXK_616CL_OTA_VERSION)' | grep -Eq '^[0-9]+\.[0-9]+$$' && echo yes),yes)
$(error AXK_616CL_OTA_VERSION 只允许 X.Y 形式；X.Y.Z 会导致 OTA 版本比较异常)
endif
ifneq ($(AXK_616CL_OTA_VERSION),$(SOURCE_FW_VERSION))
$(error AXK_616CL_OTA_VERSION 必须与固件版本 $(SOURCE_FW_VERSION) 一致)
endif
AXK_616CL_OTA_PAYLOAD ?= $(abspath $(BUILD_DIR)/build_out/axk_bl616cl.bin)
AXK_616CL_OTA_OUT     ?= $(abspath $(BUILD_DIR)/../../net_ota/axk_bl616cl_ota.bin)
AXK_616CL_OTA_PY      := $(abspath $(BUILD_DIR)/../../../../tools/make_616cl_ota.py)

.PHONY: 616cl-ota check-616cl-ota clean-ota
616cl-ota:
	@mkdir -p $(dir $(AXK_616CL_OTA_OUT))
	@python3 $(AXK_616CL_OTA_PY) --payload $(AXK_616CL_OTA_PAYLOAD) \
		--version $(AXK_616CL_OTA_VERSION) --output $(AXK_616CL_OTA_OUT)

check-616cl-ota:
	@python3 $(AXK_616CL_OTA_PY) --check --payload $(AXK_616CL_OTA_PAYLOAD) \
		--version $(AXK_616CL_OTA_VERSION) --output $(AXK_616CL_OTA_OUT)

clean-ota:
	@rm -rf $(dir $(AXK_616CL_OTA_OUT))
	@echo "[AXK][CLEAN] 已清理 $(dir $(AXK_616CL_OTA_OUT))"

$(AXK_MEDIA_BIN): $(AXK_7014_OTA_SRC) | check-7014-ota
	@mkdir -p $(dir $@)
	@cp $< $@

$(AXK_FLASH_CFG): flash_prog_cfg.ini $(AXK_MEDIA_BIN)
	@sed 's/^boot2_isp_mode[ \t]*=.*/boot2_isp_mode = $(ISP)/' $< > $@
	@printf '\n[media]\nfiledir = %s\naddress = %s\n' \
		'$(AXK_MEDIA_BIN)' '$(AXK_MEDIA_ADDR)' >> $@

command_flash = $(BL_FLASH_PROGRAM) --interface=uart --baudrate=$(BAUDRATE) \
	--port=$(COMX) --chipname=$(CHIP) --cpu_id=$(CPU_ID) --config=$(AXK_FLASH_CFG)

# 主烧录配置同时写 0xE000 与 0xF000 两张分区表；烧录后只回读两表校验。
AXK_PTABLE_POST  := $(abspath $(BUILD_DIR)/../../../../tools/flash_616cl_post.py)
AXK_PTABLE_CHECK := $(abspath $(BUILD_DIR)/../../../../tools/check_ptable.py)
AXK_PTABLE_CMD   := python3 $(AXK_PTABLE_POST) --tool "$(BL_FLASH_PROGRAM)" --port "$(COMX)" --baud "$(BAUDRATE)" --chip "$(CHIP)" --cpu-id "$(CPU_ID)" --check "$(AXK_PTABLE_CHECK)"

AXK_CHIP_DIR := $(abspath $(SDK_DEMO_PATH)/..)

.PHONY: prebuild-check apply-patches all release flash flash-only erase_flash eflash whole-flash list-components help

# boot2 版本锁定：M64P 用原版；M64L 用包含 Flash ID 0x464016 表项的版本。
# 构建前校验 SHA256，防止子模块换版后仍使用错误 boot2。
ifeq ($(AXK_BOARD),m64l)
AXK_BOOT2_SHA := 01e1121f2fdfff4553064eaa52a086ca1cb039a82fb3f06976665e4fadc8facd
else
AXK_BOOT2_SHA := 3bc29f7c3b1f066886eee4b6d74d5b52c976b4d2e1915b2afc4d985ccfbf2c7b
endif
AXK_BOOT2_BIN := $(BL_SDK_BASE)/bsp/board/$(BOARD)/config/boot2_bl616cl_isp_release_v8.2.2.bin

# 构建前检查：SDK 子模块与芯片支持可用性。
# 以 make 条件实现而非调用 shell 脚本：Windows 下 make 通过 cmd.exe 执行配方，
# 既无 POSIX 的 VAR=value 前缀、也没有可用的 bash，故检查放在 make 层。
prebuild-check:
ifeq ($(wildcard $(BL_SDK_BASE)/bsp/board/$(BOARD)),)
	$(error [AXK][BUILD] 未找到 $(BL_SDK_BASE)/bsp/board/$(BOARD)；请先执行 git submodule update --init --recursive)
endif
ifeq ($(wildcard $(BL_SDK_BASE)/drivers/soc/$(CHIP)),)
	$(error [AXK][BUILD] vendor/bouffalo_sdk 缺少 $(CHIP) 支持，请确认 SDK 版本为 v2.3.33 或更高)
endif
	@echo [AXK][BUILD] 工具链：$(if $(AXK_TOOLCHAIN_GCC),$(AXK_TOOLCHAIN_GCC),使用 PATH 中的 riscv64-unknown-elf-gcc)
	@echo [AXK][BUILD] SDK：$(BL_SDK_BASE)
	@$(PYTHON) $(AXK_CHIP_DIR)/tools/check_boot2.py $(AXK_BOOT2_BIN) $(AXK_BOOT2_SHA)

# 构建前应用 SDK 补丁（幂等）。用 cmake -P 执行脚本而非 bash：
# 本芯片构建入口是 make + cmake，需在 Windows(cmd.exe) 与 Linux 下一致可用。
# cmake 优先取 SDK 自带版本（系统 PATH 中未必有 cmake）。
AXK_PATCH_CMAKE := $(if $(wildcard $(AXK_SDK_CMAKE_DIR)/cmake),$(AXK_SDK_CMAKE_DIR)/cmake,cmake)

apply-patches:
	@$(AXK_PATCH_CMAKE) -P $(AXK_CHIP_DIR)/apply-patches.cmake

all: prebuild-check apply-patches
	@$(MAKE) --no-print-directory $(BUILD_DIR)

# 构建全部发布产物：应用固件、整片合并镜像、联网 OTA 包。
# 版本号取 config/axk_rtc_cfg.h 的 FW_VERSION（构建只读取）。
# 整片镜像目标会触发一次增量构建并更新 app.bin，OTA 包必须在其后打包，
# 否则平台包引用的是上一版固件。
release: all
	@$(MAKE) --no-print-directory whole-flash
	@$(MAKE) --no-print-directory 616cl-ota
	@echo "[AXK][RELEASE] 应用固件：$(abspath $(BUILD_DIR)/build_out/axk_bl616cl.bin)"
	@echo "[AXK][RELEASE] 联网 OTA：$(AXK_616CL_OTA_OUT)"
	@echo "[AXK][RELEASE] 合并固件：$(abspath $(BUILD_DIR)/build_out/whole_flash_bl616cl.bin)"

# 整片烧录后回读双分区表并校验；因此覆盖 SDK 的 flash 配方（动作相同，只追加后处理）。
flash: prebuild-check apply-patches $(BUILD_DIR) $(AXK_FLASH_CFG)
	$(command_flash)
	@$(AXK_PTABLE_CMD)

flash-only: prebuild-check $(AXK_FLASH_CFG)
	$(command_flash)
	@$(AXK_PTABLE_CMD)

# 合并镜像：boot2 + 分区表 + 应用固件 + 语音模块升级包，供博流烧录工具整片写入。
whole-flash: prebuild-check $(BUILD_DIR) $(AXK_FLASH_CFG)
	$(BL_FLASH_PROGRAM) --chipname=$(CHIP) --config=$(AXK_FLASH_CFG) --build
	@cp $(BL_SDK_BASE)/tools/bflb_tools/bouffalo_flash_cube/chips/$(CHIP)/img_create/whole_flash_data.bin \
		$(BUILD_DIR)/build_out/whole_flash_$(CHIP).bin
	@echo "[AXK][BUILD] 合并镜像：$(BUILD_DIR)/build_out/whole_flash_$(CHIP).bin"

erase_flash: prebuild-check
	$(BL_FLASH_PROGRAM) --interface=uart --baudrate=$(BAUDRATE) --port=$(COMX) \
		--chipname=$(CHIP) --cpu_id=$(CPU_ID) --erase --whole_chip

eflash: prebuild-check
	@$(MAKE) --no-print-directory efuse

list-components: prebuild-check
	@echo "AXK 分层组件（本芯片构建纳入）："
	@echo "  core          core/"
	@echo "  app           app/"
	@echo "  modules       见 $(AXK_CHIP_DIR)/config/axk_chip.mk（AXK_MODULES / AXK_FEATURES）"
	@echo "  components    components/"
	@echo "  config        chips/bl616cl/config/"
	@echo "SDK 注册的静态库在 CMake 配置阶段以 [register library] 逐条打印。"

help:
	@echo "BL616CL 构建入口（通常经由仓库顶层 Makefile 调用）"
	@echo "  make CHIP=bl616cl                      全量构建"
	@echo "  make CHIP=bl616cl flash p=<port>       构建并烧录"
	@echo "  make CHIP=bl616cl flash-only p=<port>  仅烧录"
	@echo "  make CHIP=bl616cl flash p=<port> ISP=1 使用 boot2 ISP 模式（复位后停留在下载模式）"
	@echo "  make CHIP=bl616cl erase_flash p=<port> 擦除整片 Flash"
	@echo "  make CHIP=bl616cl clean                清理构建产物"
	@echo "  make CHIP=bl616cl release              构建并打包发布产物（应用固件 + 联网 OTA + 合并镜像）"
	@echo "  make CHIP=bl616cl whole-flash          生成整片合并镜像"
	@echo "  make CHIP=bl616cl 616cl-ota            生成联网 OTA 平台包"
	@echo "  make CHIP=bl616cl 7014-ota             AXK_7014_OTA_PAYLOAD=<db_update_data.bin> 生成语音模块升级包"
	@echo "  make CHIP=bl616cl check-7014-ota       校验语音模块升级包"
	@echo "选项：VERSION=<x.y> 固件版本（只允许两段式）；AXK_BOARD=m64l 选择 M64L 引脚"
