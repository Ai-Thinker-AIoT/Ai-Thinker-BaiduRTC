/**
 * @file      axk_abi_compat.c
 * @brief     BL616CL 供应商 SDK 符号补齐。
 * @author    Master-Yang
 * @date      2026-09-11
 * @version   1.2.0
 *
 * 语音协议层（vb6824_* / aiio_ring_buff_* / at_ring_buff_s 等符号）由
 * chips/bl616cl/lib/libaxk_vb6824.a 提供，其源码由模组厂商交付并在本芯片上重建，
 * 构建配方见同目录 Makefile。
 *
 * 本文件承担协议层之外的符号补齐：补齐 SDK 内部按名字引用的符号（如 lwIP 的
 * 随机数源 bl_rand），以弱符号提供，便于厂商或协议栈自身的强符号定义覆盖。
 *
 * 联网 OTA 任务（http_ota_task）由 axk_http_ota.c 实现，不在本文件实现。
 */

#include <stdint.h>

#include <FreeRTOS.h>
#include <task.h>

#include "bflb_sec_trng.h"


/**
 * @brief  lwIP 的随机数源。
 *
 * SDK 通用 lwIP 端口配置把 LWIP_RAND() 映射到 bl_rand()，而该符号在厂商 SDK 中
 * 仅由蓝牙协议栈在 BL_MCU_SDK 构建下定义（本 SDK 构建不定义该宏），故此处补齐，
 * 取值来自硬件真随机数发生器（与蓝牙协议栈的实现口径一致：右移一位保留符号位）。
 * 启用 Wi-Fi 6 后 lwIP 改用无线适配层的配置（LWIP_RAND() = rand()），本符号不再
 * 被引用；以弱符号提供，便于厂商或协议栈的强符号定义覆盖。
 */
__attribute__((weak)) int bl_rand(void)
{
    uint32_t val = 0;

    if (bflb_trng_readlen((uint8_t *)&val, sizeof(val)) != 0) {
        return 0;
    }
    /* 保留符号位：返回值按 int 解释，不做全宽使用 */
    return (int)(val >> 1);
}
