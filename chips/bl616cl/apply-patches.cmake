# SDK 补丁应用器（幂等）：chips/bl616cl/patches/*.patch -> vendor/bouffalo_sdk
#
# 用法：
#   cmake -P chips/bl616cl/apply-patches.cmake      # 手工执行
#   make CHIP=bl616cl                               # 构建时自动执行（见 build/Makefile）
#
# 用 CMake 脚本而不是 shell 脚本实现：本芯片的构建入口是 make + cmake，
# 且构建脚本需在 Windows(cmd.exe) 与 Linux 下行为一致（无 bash 依赖）。

get_filename_component(AXK_CHIP_DIR "${CMAKE_CURRENT_LIST_FILE}" DIRECTORY)
get_filename_component(AXK_SDK_DIR "${AXK_CHIP_DIR}/../../vendor/bouffalo_sdk" ABSOLUTE)

if(NOT IS_DIRECTORY "${AXK_SDK_DIR}")
    message(FATAL_ERROR
        "[AXK][PATCH] 未找到 SDK 目录：${AXK_SDK_DIR}\n"
        "[AXK][PATCH] 请先执行 git submodule update --init --recursive")
endif()

file(GLOB AXK_SDK_PATCHES "${AXK_CHIP_DIR}/patches/*.patch")
if(NOT AXK_SDK_PATCHES)
    message(STATUS "[AXK][PATCH] 无补丁文件，跳过")
    return()
endif()

set(AXK_PATCH_FAILED FALSE)
foreach(axk_patch IN LISTS AXK_SDK_PATCHES)
    get_filename_component(axk_patch_name "${axk_patch}" NAME)

    execute_process(COMMAND git apply --check "${axk_patch}"
        WORKING_DIRECTORY "${AXK_SDK_DIR}"
        RESULT_VARIABLE axk_rc_new OUTPUT_QUIET ERROR_QUIET)

    if(axk_rc_new EQUAL 0)
        execute_process(COMMAND git apply "${axk_patch}"
            WORKING_DIRECTORY "${AXK_SDK_DIR}"
            RESULT_VARIABLE axk_rc_apply OUTPUT_QUIET ERROR_QUIET)
        if(axk_rc_apply EQUAL 0)
            message(STATUS "[AXK][PATCH] APPLIED  ${axk_patch_name}")
        else()
            message(SEND_ERROR "[AXK][PATCH] 应用失败：${axk_patch_name}")
            set(AXK_PATCH_FAILED TRUE)
        endif()
    else()
        # 反向校验通过说明补丁已应用过，幂等跳过
        execute_process(COMMAND git apply -R --check "${axk_patch}"
            WORKING_DIRECTORY "${AXK_SDK_DIR}"
            RESULT_VARIABLE axk_rc_rev OUTPUT_QUIET ERROR_QUIET)
        if(axk_rc_rev EQUAL 0)
            message(STATUS "[AXK][PATCH] SKIPPED  ${axk_patch_name}（已应用）")
        else()
            message(SEND_ERROR
                "[AXK][PATCH] 补丁与当前 SDK 状态不一致：${axk_patch_name}\n"
                "[AXK][PATCH] 请确认 vendor/bouffalo_sdk 位于补丁对应的基线版本")
            set(AXK_PATCH_FAILED TRUE)
        endif()
    endif()
endforeach()

if(AXK_PATCH_FAILED)
    message(FATAL_ERROR "[AXK][PATCH] 存在未成功处理的补丁，构建中止")
endif()
