## @file      bouffalo.mk
## @brief     core 组件（可移植核心库：业务逻辑 + PAL 契约 + 平台实现）
## @note      port/<chip> 为 core 内嵌的 PAL 实现，由 AXK_CHIP 选择（缺省 bl602）；
##            app 层芯片适配在 chips/<chip>/hal，二者职责不同。

# PAL 实现目录按芯片选择：芯片构建胶水传入，缺省保持 bl602 不变
AXK_CHIP ?= bl602

COMPONENT_ADD_INCLUDEDIRS := api pal/api internal

COMPONENT_SRCDIRS := src port/$(AXK_CHIP)
