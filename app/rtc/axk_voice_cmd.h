/**
 * @file      axk_voice_cmd.h
 * @brief     7014 离线设备命令分发接口
 * @author    Master-Yang
 * @date      2026-11-17
 * @version   1.0.0
 *
 * 7014 在 ASR 文本帧前加 `0xAC 0x01 <命令 ID>` 前缀；本模块按 ID 分发：
 * - 音量：在线优先、离线兜底；
 * - 灯光：本地状态 LED + MCP JSON；
 * - 音乐：云端播放边界；
 * - 其余设备命令：发布 AXK_EVENT_VOICE_CMD，由 MCP 输出 mcp_set JSON。
 *
 * 执行路径由 `mcp-mode 0|1` 切换：本地路径立即回复；MCP 路径等待
 * mcp-responsive 事件，5 秒超时或应答失败播 46 号失败提示。
 */

#ifndef AXK_VOICE_CMD_H
#define AXK_VOICE_CMD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* 离线命令执行路径 */
typedef enum {
    AXK_VOICE_PATH_LOCAL = 0,   /* 本地执行：灯等本机动作 + 立即回复 */
    AXK_VOICE_PATH_MCP = 1,     /* MCP 执行：JSON 下发 MCU，等应答后回复 */
} axk_voice_path_t;

/**
 * @brief  查询当前离线命令执行路径。
 * @return 当前路径（AXK_VOICE_PATH_LOCAL / AXK_VOICE_PATH_MCP）
 */
uint8_t axk_voice_path_get(void);

/**
 * @brief  设置离线命令执行路径（不持久化，复位回默认 0）。
 * @param[in]  path  目标路径
 */
void axk_voice_path_set(uint8_t path);

/**
 * @brief  发布一条 UART-MCP 设备命令（mcp_set）。
 * @param[in]  tool       工具名，如 air_conditioner
 * @param[in]  action     动作名，如 on/set_temp
 * @param[in]  cmd_id     7014 词表 ID；在线专用 set_* 传 0
 * @param[in]  has_value  是否带数值
 * @param[in]  value      数值（set_temp/set_speed/set）
 * @note   音量只在本机执行，本函数对 volume 直接忽略；灯/空调/风扇等
 *         由 MCU 执行。云端 [F] 与 7014 离线命令共用同一 JSON 格式。
 */
void axk_voice_cmd_publish_mcp(const char *tool, const char *action, uint8_t cmd_id,
                               bool has_value, int value);

/* 云端 [F] 的 MCU 应答回调：ok=true 回成功文案，false 回失败文案。 */
typedef void (*axk_voice_cloud_ack_cb_t)(const char *sid, bool ok,
                                         const char *msg);

/**
 * @brief  注册云端 [F] 的 ACK 发送回调（由语音管线注册）。
 * @param[in]  cb  回调；NULL 取消
 */
void axk_voice_cmd_set_cloud_ack_cb(axk_voice_cloud_ack_cb_t cb);

/**
 * @brief  云端 [F] 设备动作登记 pending，等 MCU 的 mcp-responsive。
 * @param[in]  sid       云端 session_id
 * @param[in]  ok_msg    MCU 执行成功时回给云端的文案
 * @param[in]  fail_msg  MCU 失败或超时回给云端的文案
 * @return  true 已登记，ACK 由应答回调发送；false 已有 pending 或定时器不可用
 * @note   与 7014 离线命令共用一条 pending；同一时刻只允许一条。
 */
bool axk_voice_cmd_mcp_pending_begin_cloud(const char *sid,
                                           const char *ok_msg,
                                           const char *fail_msg);

/**
 * @brief  初始化 MCP 应答闭环（创建超时定时器并订阅应答事件）。
 * @note   需在事件总线与调度器就绪后调用；重复调用幂等。
 */
void axk_voice_cmd_init(void);

/**
 * @brief  分发一条 7014 离线设备命令。
 * @param[in]  cmd_id  41 条词表 ID（0-40）
 * @param[in]  text    识别文本（不要求 NUL 结尾）
 * @param[in]  len     文本长度
 * @return  0 已处理；负值参数错误
 */
int axk_voice_cmd_dispatch(uint8_t cmd_id, const char *text, uint16_t len);

/**
 * @brief  判断云端 ASR 文本是否精确命中离线设备/灯光命令。
 * @param[in]  text  云端 ASR 文本（不要求 NUL 结尾）
 * @param[in]  len   文本长度
 * @return  true 命中 33 条设备/灯光命令之一；false 未命中
 * @note    仅去掉首尾空白和句末标点后精确比较；正常云端提问不会被误判。
 */
bool axk_voice_cmd_is_device_text(const char *text, size_t len);

/**
 * @brief  按云端 ASR 文本分发设备命令（云端兜底路径）。
 * @param[in]  text  云端 ASR 文本（不要求 NUL 结尾）
 * @param[in]  len   文本长度
 * @return  0 已处理/重复/未命中；负值参数错误
 * @note    与 0xAC 离线路径共用同一 ID 分发和去重窗口；云端先到则离线后到
 *          被忽略，离线先到则云端后到被忽略，避免同一条语音执行两次。
 */
int axk_voice_cmd_dispatch_text(const char *text, size_t len);

#endif /* AXK_VOICE_CMD_H */
