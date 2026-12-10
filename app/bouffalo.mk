## @file      bouffalo.mk
## @brief     app 组件（芯片无关业务层：启动编排 / RTC 会话 / 配网 / OTA）
## @note      hal/api 目录只有契约头，无源码；各子目录互为 include root。
##            本构建的源目录按目录列举且不递归，故子目录（如 webprov）单独列出。

COMPONENT_ADD_INCLUDEDIRS := . common hal/api rtc provisioning provisioning/webprov ota

ifeq ($(AXK_USE_PREBUILT),1)
# 使用 lib/<chip>/ 提供的库；源码只编译此处列出的目录。
COMPONENT_SRCDIRS := common provisioning ota
else
COMPONENT_SRCDIRS := common rtc provisioning provisioning/webprov ota
endif
