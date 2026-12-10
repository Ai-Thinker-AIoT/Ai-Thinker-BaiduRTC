/**
 * @file      app_main.h
 * @brief     应用启动入口
 * @author    Master-Yang
 * @date      2026-08-28
 * @version   1.0.0
 */

#ifndef AXK_APP_MAIN_H
#define AXK_APP_MAIN_H

/**
 * @brief  启动 WiFi 相关任务（WiFi 入口 + OTA LED）。
 */
void axk_app_start_wifi_tasks(void);

/**
 * @brief  应用入口：完成运行配置加载、外设与模块初始化、任务编排。
 * @return  0 成功；负值错误码
 */
int axk_app_main(void);

#endif /* AXK_APP_MAIN_H */
