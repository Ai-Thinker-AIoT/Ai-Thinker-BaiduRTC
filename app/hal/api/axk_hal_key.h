/**
 * @file      axk_hal_key.h
 * @brief     BOOT 按键 HAL 契约。
 * @author    Master-Yang
 * @date      2026-11-30
 * @version   1.0.0
 *
 * 只暴露恢复出厂所需的 BOOT 键状态；按键去抖与长按判定由 app 层完成。
 */

#ifndef AXK_HAL_KEY_H
#define AXK_HAL_KEY_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief  初始化 BOOT 按键引脚为输入。
 * @return 0 成功；-1 失败。
 */
int axk_hal_key_boot_init(void);

/**
 * @brief  读取 BOOT 按键是否按下。
 * @return true 表示按下（高电平）；false 表示未按下或读取失败。
 */
bool axk_hal_key_boot_pressed(void);

#ifdef __cplusplus
}
#endif

#endif /* AXK_HAL_KEY_H */
