## @file      bouffalo.mk
## @brief     工程胶水组件（当前为空）
## @note      应用入口（main）由 app 组件提供；本组件保留作为工程级
##            （链接脚本/全局符号等）扩展点。

# 预编译库：链接 lib/bl602 下的库文件；整包拉入以保证入口与注册表进入链接。
# libaxk_vb6824.a 与 components/vb6824 源码组件区分库名，避免链接器 -l 撞名。
ifeq ($(AXK_USE_PREBUILT),1)
COMPONENT_ADD_LDFLAGS += -L$(COMPONENT_PATH)/../../../../lib/bl602 \
                         -Wl,--whole-archive -laxk_private -Wl,--no-whole-archive \
                         -laxk_vb6824 -laxk_ota -lchip_bind
COMPONENT_ADD_LINKER_DEPS += $(COMPONENT_PATH)/../../../../lib/bl602/libaxk_private.a \
                             $(COMPONENT_PATH)/../../../../lib/bl602/libaxk_vb6824.a \
                             $(COMPONENT_PATH)/../../../../lib/bl602/libaxk_ota.a \
                             $(COMPONENT_PATH)/../../../../lib/bl602/libchip_bind.a
else
COMPONENT_ADD_LDFLAGS += -L$(COMPONENT_PATH)/../../lib -laxk_vb6824 -laxk_ota
COMPONENT_ADD_LINKER_DEPS += $(COMPONENT_PATH)/../../lib/libaxk_vb6824.a \
                             $(COMPONENT_PATH)/../../lib/libaxk_ota.a
endif
