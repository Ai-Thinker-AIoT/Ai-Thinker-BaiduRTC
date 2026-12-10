/**
 * @file      bl_sys.h
 * @brief     BL616CL 系统接口声明：上电复位
 * @author    Master-Yang
 * @date      2026-09-16
 * @version   1.0.0
 *
 * 声明 SDK 提供的 bl_sys_reset_por()，供平台层在需要整机复位时调用。
 */

#ifndef AXK_BL_SYS_SHIM_H
#define AXK_BL_SYS_SHIM_H

/** @brief 触发主控上电复位（POR）。 */
int bl_sys_reset_por(void);

#endif /* AXK_BL_SYS_SHIM_H */
