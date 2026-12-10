/**
 * @file      factory_reset.h
 * @brief     恢复出厂设置编排接口。
 * @author    Master-Yang
 * @date      2026-11-30
 * @version   0.3.0
 *
 * BOOT 长按触发、云端出厂固件回退、配置清理与重启前播报。
 */

#ifndef AXK_FACTORY_RESET_APP_H
#define AXK_FACTORY_RESET_APP_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief  初始化 BOOT 按键检测并创建长按任务。
 */
void axk_factory_reset_init(void);

/**
 * @brief  恢复出厂流程是否正在执行。
 */
bool axk_factory_reset_is_active(void);

#ifdef __cplusplus
}
#endif

#endif /* AXK_FACTORY_RESET_APP_H */
