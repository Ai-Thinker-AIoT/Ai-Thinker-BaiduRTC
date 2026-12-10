/**
 * @file      axk_chip.h
 * @brief     BL616CL 参考配置：初始化接口
 * @author    Master-Yang
 * @date      2026-09-11
 * @version   1.0.0
 *
 * 芯片参考配置统一初始化入口：负责注入产品语音资源，
 * 参考硬件的外设初始化（LED/按键等）挂载于此。
 */

#ifndef AXK_CHIP_H
#define AXK_CHIP_H

/**
 * @brief  芯片参考配置初始化。
 * @return  0 成功；负值错误码
 */
int axk_chip_init(void);

#endif /* AXK_CHIP_H */
