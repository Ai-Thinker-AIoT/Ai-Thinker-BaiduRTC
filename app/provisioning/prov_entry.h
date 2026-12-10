/**
 * @file      prov_entry.h
 * @brief     配网入口对外接口（应用层唯一入口）。
 * @author    Master-Yang
 * @date      2026-09-27
 * @version   1.0.0
 */

#ifndef AXK_PROV_ENTRY_H
#define AXK_PROV_ENTRY_H

#include <stdbool.h>

/**
 * @brief  进入配网（应用层唯一入口）。
 *
 * 当前实现为网页配网：起热点与配网页，用户在手机浏览器里完成配置。
 * 与芯片相关的回退只有一种——实现不具备热点能力时退回 BLE 配网。
 * 会话进行中调用会先结束会话；提示音在切换完成后播放。
 *
 * @return  0 成功（或已在本芯片可用的配网方式中）；负值为启动失败原因
 */
int  axk_prov_enter(void);

/**
 * @brief  退出配网（两种配网方式都尝试收尾，幂等）。
 * @return  0 成功；负值为收尾失败原因（如服务任务未按时退出）
 */
int  axk_prov_stop(void);

/**
 * @brief  当前是否处于配网中（任一配网方式）。
 */
bool axk_prov_is_active(void);

/**
 * @brief  配网是否仍占用射频、需要把云端建联挡回去。
 *
 * @note   网页配网成功后热点会短暂保留（页面展示结果、手机重连），
 *         但此时联网已恢复，不应再阻塞云端建联。
 */
bool axk_prov_blocks_connect(void);

#endif /* AXK_PROV_ENTRY_H */
