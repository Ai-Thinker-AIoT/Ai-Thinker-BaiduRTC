/**
 * @file      axk_utf8.h
 * @brief     UTF-8 DFA 解码工具（axk_baiduRTC_os 内部使用）。
 * @author    Bjoern Hoehrmann (DFA table), adapted by axk_baiduRTC_os
 * @date      2026-08-12
 * @version   1.0.0
 *
 * 核心 WebSocket 客户端依赖本解码器进行负载码点计数。DFA 基于：
 *   https://bjoern.hoehrmann.de/utf-8/decoder/dfa/
 */

#ifndef AXK_UTF8_H
#define AXK_UTF8_H

#include <stdlib.h>
#include <stdint.h>

#define AXK_UTF8_ACCEPT 0
#define AXK_UTF8_REJECT 1

#ifdef __cplusplus
extern "C" {
#endif

/** UTF-8 DFA 状态转移表（Bjoern Hoehrmann）。 */
static const uint8_t axk_utf8d[] = {
  0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0, /* 00..1f */
  0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0, /* 20..3f */
  0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0, /* 40..5f */
  0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0, /* 60..7f */
  1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9, /* 80..9f */
  7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7, /* a0..bf */
  8,8,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2, /* c0..df */
  0xa,0x3,0x3,0x3,0x3,0x3,0x3,0x3,0x3,0x3,0x3,0x3,0x3,0x4,0x3,0x3,   /* e0..ef */
  0xb,0x6,0x6,0x6,0x5,0x8,0x8,0x8,0x8,0x8,0x8,0x8,0x8,0x8,0x8,0x8, /* f0..ff */
  0x0,0x1,0x2,0x3,0x5,0x8,0x7,0x1,0x1,0x1,0x4,0x6,0x1,0x1,0x1,0x1, /* s0..s0 */
  1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,0,1,1,1,1,1,0,1,0,1,1,1,1,1,1, /* s1..s2 */
  1,2,1,1,1,1,1,2,1,2,1,1,1,1,1,1,1,1,1,1,1,1,1,2,1,1,1,1,1,1,1,1, /* s3..s4 */
  1,2,1,1,1,1,1,1,1,2,1,1,1,1,1,1,1,1,1,1,1,1,1,3,1,3,1,1,1,1,1,1, /* s5..s6 */
  1,3,1,1,1,1,1,3,1,3,1,1,1,1,1,1,1,3,1,1,1,1,1,1,1,1,1,1,1,1,1,1, /* s7..s8 */
};

/**
 * @brief 统计字节字符串中的 UTF-8 码点数量（DFA 扫描）。
 *
 *  @param[in]  s     以 NUL 结尾的输入字符串。
 *  @param[out] count 接收码点数量。
 *  @return     状态码。
 *  @retval     AXK_UTF8_ACCEPT  解码在 ACCEPT 状态结束（UTF-8 合法）。
 *  @retval     AXK_UTF8_REJECT  遇到非法字节序列。
 *  @note       内部工具，用于 WebSocket 负载校验。
 *  @see        axk_utf8_decode()
 */
int axk_utf8_count_code_points(uint8_t *s, size_t *count);

/**
 * @brief 增量式 UTF-8 DFA 解码器（逐字节输入）。
 *
 *  @param[in]  state  DFA 状态（跨调用保持）。
 *  @param[in]  codep  累积的码点。
 *  @param[in]  byte   下一个输入字节。
 *  @return     新的 DFA 状态（AXK_UTF8_ACCEPT / AXK_UTF8_REJECT / 中间状态）。
 *  @note       每次喂入一个字节；参见 Hoehrmann 的 DFA 文章。
 *  @see        axk_utf8_count_code_points()
 */
uint32_t axk_utf8_decode(uint32_t *state, uint32_t *codep, uint32_t byte);

#ifdef __cplusplus
}
#endif

#endif /* AXK_UTF8_H */
