#
# Ai-Thinker-BaiduRTC 顶层构建入口
#
# 用法：
#   make [CHIP=bl602]             全量构建（默认芯片 bl616cl）
#   make flash p=/dev/ttyACM0     构建并烧录（端口可选）
#   make flash-only / erase_flash 仅烧录 / 擦除
#   make whole-flash              生成整片合并镜像（供烧录工具整片写入）
#   make clean / clean-all / list-components / help
#   固件版本号：写在 chips/<chip>/config 的产品配置头文件里，构建只读取
#
# 分工：
# - 本文件只负责"选芯片 + 分派到芯片构建胶水"；
# - 原厂构建方式（SDK 组件清单 / 补丁 / 链接 / 产品宏）封装在
#   chips/<chip>/build/Makefile，是换芯片时唯一需要新增的地方。

CHIP ?= bl616cl

CHIP_BUILD_DIR := chips/$(CHIP)/build

ifeq ($(wildcard $(CHIP_BUILD_DIR)/Makefile),)
$(error [BUILD] 未找到 $(CHIP_BUILD_DIR)/Makefile，请检查 CHIP 取值)
endif

.PHONY: all release flash flash-only erase_flash eflash whole-flash clean clean-all list-components help ota ota-preview 7014-ota check-7014-ota 616cl-ota check-616cl-ota check

all:
	$(MAKE) -C $(CHIP_BUILD_DIR) all

# 双芯片构建 + 架构/资源/主机测试闸门：提交前与 CI 使用。
# BL602 是资源短板：任一芯片构建失败、分层越界、静态余量低于下限都返回非零。
check:
	python3 tools/check_public_comments.py --strict
	$(MAKE) CHIP=bl602
	$(MAKE) CHIP=bl616cl
	tools/check-arch.sh
	cd core/tests && $(MAKE) run
	tools/ram-budget.sh --strict

# 公开注释/文案扫描：CI 与公开仓发布前使用。
check-public-comments:
	python3 tools/check_public_comments.py --strict

# 只扫当前改动：本地提交前使用，适合 PR 增量检查。
check-public-comments-changed:
	python3 tools/check_public_comments.py --changed --strict

release:
	$(MAKE) -C $(CHIP_BUILD_DIR) release

7014-ota:
	$(MAKE) -C $(CHIP_BUILD_DIR) 7014-ota

check-7014-ota:
	$(MAKE) -C $(CHIP_BUILD_DIR) check-7014-ota

616cl-ota:
	$(MAKE) -C $(CHIP_BUILD_DIR) 616cl-ota

check-616cl-ota:
	$(MAKE) -C $(CHIP_BUILD_DIR) check-616cl-ota

flash:
	$(MAKE) -C $(CHIP_BUILD_DIR) flash

flash-only:
	$(MAKE) -C $(CHIP_BUILD_DIR) flash-only

erase_flash:
	$(MAKE) -C $(CHIP_BUILD_DIR) erase_flash

whole-flash:
	$(MAKE) -C $(CHIP_BUILD_DIR) whole-flash

eflash:
	$(MAKE) -C $(CHIP_BUILD_DIR) eflash

clean:
	$(MAKE) -C $(CHIP_BUILD_DIR) clean
ifeq ($(CHIP),bl616cl)
	$(MAKE) -C $(CHIP_BUILD_DIR) clean-ota
endif

clean-all:
	$(MAKE) -C chips/bl602/build clean
	$(MAKE) -C chips/bl616cl/build clean
	$(MAKE) -C chips/bl616cl/build clean-ota

list-components:
	$(MAKE) -C $(CHIP_BUILD_DIR) list-components

help:
	@echo "Ai-Thinker-BaiduRTC 构建入口（默认芯片 bl616cl）"
	@echo "  make [CHIP=<chip>]        全量构建（默认 bl616cl）"
	@echo "  make release              构建全部发布产物（应用、OTA 包、合并镜像）"
	@echo "  make flash p=/dev/ttyACM0 构建并烧录"
	@echo "  make whole-flash          生成整片合并镜像"
	@echo "  固件版本号：见 chips/<chip>/config 的产品配置头文件（构建只读取）"
	@echo "  make 616cl-ota            BL616CL 联网 OTA 包"
	@echo "  make 7014-ota             7014 语音包 OTA（需 AXK_7014_OTA_PAYLOAD）"
	@echo "  make clean                清理当前芯片构建产物（BL616CL 含 OTA 包）"
	@echo "  make clean-all            清理 bl602/bl616cl 构建产物与 616CL OTA 包"
	@echo "  make check                双芯片构建 + 架构自检 + 主机测试 + 资源闸门"
	@echo "  make CHIP=bl602 ota       BL602 OTA 打包（tools/ota-pack.sh）"
	@echo "  make CHIP=bl602 ota-preview 预览 BL602 OTA 打包计划（不构建）"

ota:
ifeq ($(CHIP),bl602)
	@bash tools/ota-pack.sh
else
	$(error make ota 仅支持 CHIP=bl602；BL616CL 用 616cl-ota 或 7014-ota)
endif

ota-preview:
ifeq ($(CHIP),bl602)
	@bash tools/ota-pack.sh --preview
else
	$(error make ota-preview 仅支持 CHIP=bl602)
endif
