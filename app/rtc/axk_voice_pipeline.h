/**
 * @file      axk_voice_pipeline.h
 * @brief     离线/在线统一命令：设备侧接收、状态、去重与执行入口
 * @author    Master-Yang
 * @date      2026-12-03
 * @version   1.0.0
 *
 * 本模块把云端 `[F]:` 功能调用和 7014 离线命令归一到 axk_voice_action
 * 的动作表；只编译在 AXK_UNIFIED_CMD_ENABLE=1 的芯片（BL616CL）。
 *
 * 线程模型：`[F]:` 回调运行在 WebSocket 读任务，离线命令运行在 UART/ASR
 * 任务；状态和去重表用互斥锁保护。动作本身是 demo 级瞬时操作，不阻塞。
 */

#ifndef AXK_VOICE_PIPELINE_H
#define AXK_VOICE_PIPELINE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "axk_voice_action.h"

/**
 * @brief  初始化状态表、去重表、队列，并注册 [F]: 回调。
 * @note   在 axk_client_init() 之后、连接就绪前调用；重复调用幂等。
 */
void axk_voice_pipeline_init(void);

/**
 * @brief  检查并占用一次执行权（跨来源去重）。
 * @param[in]  action_index  动作表索引
 * @param[in]  source        来源
 * @param[in]  now_ms        当前毫秒
 * @return true 应执行且已登记；false 窗口内跨来源重复
 * @note   返回 true 后调用方必须执行动作；执行失败可调用 unmark 撤销登记。
 */
bool axk_voice_pipeline_claim(uint8_t action_index, axk_vc_source_t source, uint32_t now_ms);

/**
 * @brief  撤销一次 claim（动作参数非法/执行失败时）。
 * @param[in]  action_index  动作表索引
 */
void axk_voice_pipeline_unmark(uint8_t action_index);

/**
 * @brief  按动作表更新状态。
 * @param[in]  action_index  动作表索引
 * @param[in]  has_value     是否带 value
 * @param[in]  value         动作参数
 * @param[in]  source        来源
 * @return true 更新成功；false 动作不存在或参数越界
 */
bool axk_voice_pipeline_apply(uint8_t action_index, bool has_value, int value,
                              axk_vc_source_t source);

/**
 * @brief  记录最近一条云端 ASR 文本（仅 final）。
 * @param[in]  text   文本（不要求 NUL 结尾）
 * @param[in]  len    长度
 * @param[in]  final  是否最终结果
 * @note   用于在线时仲裁 7014 KWS 误触发；只保留最后一条。
 */
void axk_voice_pipeline_note_asr(const char *text, size_t len, bool final);

/**
 * @brief  标记本回合已由设备本地处理。
 * @param[in]  text  触发本地处理的 ASR 文本
 * @param[in]  len   长度
 * @note   本回合内云端 [F] 只回执不执行；下一句 ASR final 用
 *         axk_voice_pipeline_note_turn_final() 清除。
 */
void axk_voice_pipeline_mark_turn_local(const char *text, size_t len);

/**
 * @brief  处理新一句 ASR final 的回合归属。
 * @param[in]  text  本句 ASR 文本
 * @param[in]  len   长度
 * @note   同一设备+动作+数值的晚到 final 保留本地归属，避免重复执行；
 *         真正的新句子才清除。
 */
void axk_voice_pipeline_note_turn_final(const char *text, size_t len);

/**
 * @brief  查询当前回合是否仍由本地拥有。
 * @return true 本地回合（云端 [F] 只空回执）；false 云端回合
 *
 * 用于避免本地命令的云端 final 触发 5 秒 ASR 上行保持，堵住下一句查询。
 */
bool axk_voice_pipeline_turn_is_local(void);

/**
 * @brief  把设备紧凑状态作为动态变量发给云端。
 * @note   会话 READY 后和每次动作后调用；云端只作上下文，查询仍以设备为准。
 */
void axk_voice_pipeline_send_state_variables(void);

/**
 * @brief  尝试用设备状态直接回答一句状态查询。
 * @param[in]  text  云端 ASR final 文本（不要求 NUL 结尾）
 * @param[in]  len   长度
 * @return true 已发送 [B]:[BEGIN] + [TTS] 本地答案；false 不是纯状态查询
 *
 * 用于“空调现在开着呢”这类模型容易直接编答案的陈述语气查询；先打断
 * 云端模型回复，再用设备状态表生成答案，保证查询结果与设备一致。
 */
bool axk_voice_pipeline_try_answer_query(const char *text, size_t len);

/**
 * @brief  云端 TTS 结束仍未收到 [F] 时，补播挂起的本地答复。
 * @return true 已补播；false 没有挂起答复或已过期
 * @note   在对话状态回到 IDLE 时调用；只在设备动作/查询的回复被挂起、
 *         且云端这一轮没有函数调用时命中，避免“请稍等”后没有下文。
 */
bool axk_voice_pipeline_flush_deferred_reply(void);

/**
 * @brief  记录本回合云端 TTS 已经真正开口。
 * @note   在对话状态进入 SPEAKING 且云端 TTS 有效时调用；IDLE 兜底补播
 *         看到该标记就丢弃本地答复，避免云端一句话后本地再补一句。
 */
void axk_voice_pipeline_note_cloud_tts(void);

/**
 * @brief  记录设备侧刚刚播报过一次本地回复音。
 * @note   7014/MCP 路径先执行且已经播过声时，云端 final 的重复动作不再挂起
 *         回复，避免同一动作播两遍；MCP 模式没播声时不会调用本函数。
 */
void axk_voice_pipeline_note_local_voice(void);

/**
 * @brief  按“设备词 + 动作词”解析并执行一句云端 ASR final。
 * @param[in]  text  云端 ASR final 文本
 * @param[in]  len   长度
 * @return true 已执行、追问或本地拒绝；false 不是可解析的控制命令
 *
 * 支持倒装（空调打开）、同义词（台灯/电扇/声音）和带值（调到24度）。
 * 只在设备与动作唯一时执行；歧义时本地追问并保存 10 秒待执行意图。
 */
bool axk_voice_pipeline_try_execute_text(const char *text, size_t len);

/**
 * @brief  接续上一条歧义追问：用户只补设备名时执行待执行意图。
 * @param[in]  text  云端 ASR final 文本
 * @param[in]  len   长度
 * @return true 已执行或再次追问；false 没有待执行意图或文本不是设备名
 */
bool axk_voice_pipeline_try_resolve_pending(const char *text, size_t len);

/**
 * @brief  本地执行/回复去重守卫。
 * @param[in]  key  归一化键（如 "act:fan/on"、"unknown:手机"）
 * @return true 首次，可执行/回复；false 1.2 秒内同键已处理过
 * @note   只用于同一句 final 的重复上报；跨来源去重仍由 claim 负责。
 */
bool axk_voice_pipeline_dup_guard(const char *key);

/**
 * @brief  尝试用设备侧待确认动作回答“要/不要”。
 * @param[in]  text  云端 ASR final 文本
 * @param[in]  len   长度
 * @return true 已执行/取消并本地播报；false 没有待确认动作或文本不是确认
 */
bool axk_voice_pipeline_try_confirm_text(const char *text, size_t len);

/**
 * @brief  尝试本地执行无设备名的相对指令（“再调高一点”）。
 * @param[in]  text  云端 ASR final 文本
 * @param[in]  len   长度
 * @return true 已按最近动作执行并本地播报；false 不是可解析的相对指令
 */
bool axk_voice_pipeline_try_handle_relative_text(const char *text, size_t len);

/**
 * @brief  拒绝没有受控设备名的开关指令（“打开手机”）。
 * @param[in]  text  云端 ASR final 文本
 * @param[in]  len   长度
 * @return true 已本地回复“没有这个设备”；false 不是这类指令
 */
bool axk_voice_pipeline_try_reject_unknown_device(const char *text, size_t len);

/**
 * @brief  判断一条离线动作是否被最近的云端 ASR 文本否定。
 * @param[in]  action_index  动作表索引
 * @return true 可以执行；false 最近 ASR 谈的是同一设备但没有该动作关键词，
 *         应按误触发丢弃，交给云端处理。
 * @note   只在 source=OFFLINE 且在线会话内调用。
 */
bool axk_voice_pipeline_offline_allowed(uint8_t action_index);

/**
 * @brief 判断 7014 命中是否与最近一句云端 final 一致。
 *
 * @param[in]  device  7014 命令的设备
 * @param[in]  action  7014 命令的动作
 * @return true 可执行；false 最近 final 是查询或不同设备/动作，视为误触发
 *
 * 用于防止“查询空调”刚 final、7014 误报“女性清洗”时接管本回合，
 * 把云端查询 [F] 当成重复动作丢掉。只检查 final 后 800ms 内的命中。
 */
bool axk_voice_pipeline_local_hit_allowed(const char *device, const char *action);

#endif /* AXK_VOICE_PIPELINE_H */
