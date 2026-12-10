/**
 * @file      axk_voic_cfg.h
 * @brief     角色语音资源选择器
 * @author    AXK Team
 * @date      2025-11-18
 * @version   0.1
 *
 * @copyright Ai-Thinker co.,ltd (c) 2025
 *
 * 按编译期 ROLE_* 宏选择对应角色的语音数组头文件；
 * 未定义任何角色宏时编译报错（强制显式选择）。
 */

#ifndef AXK_VOIC_CFG_H
#define AXK_VOIC_CFG_H

#if defined ROLE_DEFAULT

#include "voice/baidu_rtc_voic.h"

#elif defined ROLE_WWXH_En

#include "voice/WWXH_En_voic.h"

#elif defined ROLE_WWXH_Zh
#include "voice/WWXH_Zh_voic.h"
#elif defined ROLE_LJNH_Zh
#include "voice/LJNH_Zh_voic.h"
#elif defined ROLE_TCTS_Zh
#include "voice/TCTS_Zh_voic.h"
#elif defined ROLE_XZPQ_Zh
#include "voice/XZPQ_Zh_voic.h"
#elif defined ROLE_GXBG_Zh
#include "voice/GXBG_Zh_voic.h"
#else

#error "Please define role"

#endif /* AXK_VOIC_CFG_H */

/* 离线命令回复音（30-45）与角色无关，统一编入。 */
#include "voice/AXK_reply_voic.h"

/* 该角色是否带「联网失败，请处理」这条音频（系统语音表 27 号）。
 * 缺失的角色由芯片语音表退化为「联网失败」（21 号），保证 27 号索引在各角色下都有效。 */
#if defined ROLE_WWXH_Zh || defined ROLE_WWXH_En || defined ROLE_TCTS_Zh || \
    defined ROLE_XZPQ_Zh || defined ROLE_GXBG_Zh
#define AXK_VOIC_HAS_QING_CHU_LI 1
#else
#define AXK_VOIC_HAS_QING_CHU_LI 0
#endif

#endif /* AXK_VOIC_CFG_H */
