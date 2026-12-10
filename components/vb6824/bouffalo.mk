## @file      bouffalo.mk
## @brief     vb6824 语音芯片组件（主控 UART 桥接源码）
## @note      协议函数由预编译库提供（ABI，勿改名）；库文件集中存放于
##            chips/<chip>/lib/，由芯片构建胶水链接。

COMPONENT_ADD_INCLUDEDIRS := .

ifeq ($(AXK_USE_PREBUILT),1)
COMPONENT_SRCDIRS :=
else
COMPONENT_SRCDIRS := .
endif
