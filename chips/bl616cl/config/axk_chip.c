/**
 * @file      axk_chip.c
 * @brief     BL616CL 参考配置：初始化实现
 * @author    Master-Yang
 * @date      2026-09-15
 * @version   1.0.0
 *
 * 职责：向核心库注入 50 段系统语音资源表（index 1-50，9~19 为空槽）、
 * 初始化状态指示灯，并提供 OTA 运行标志的兼容符号。
 */

#include <stdbool.h>

#include "axk_chip.h"
#include "axk_hw_cfg.h"
#include "axk_pal/axk_pal_gpio.h"
#include "axk_rtc_audio.h"
#include "axk_voic_cfg.h"

/* ABI: 预编译库引用该符号，禁止改名。语音模块串口升级与联网 OTA 下载期间
 * 置 true，连接管理与状态灯据此推迟建连并闪烁。 */
bool ota_running = false;

/* 系统语音提示表：index 1..29 对应产品语音资源；9~19 为空槽（源文件保留未编入）。 */
static const axk_voic_entry_t s_sys_voic_table[] = {
    { wo_zai_opus, sizeof(wo_zai_opus) },                                /* 1: 我在这里 */
    { kai_shi_pei_wang_opus, sizeof(kai_shi_pei_wang_opus) },            /* 2: 开始配网 */
    { lian_wang_zhong_opus, sizeof(lian_wang_zhong_opus) },              /* 3: 正在联网 */
    { wang_luo_yi_lian_jie_she_bei_ji_huo_zhong_opus,
      sizeof(wang_luo_yi_lian_jie_she_bei_ji_huo_zhong_opus) },          /* 4: 网络已连接，设备激活中 */
    { huan_xing_wo_opus, sizeof(huan_xing_wo_opus) },                    /* 5: 唤醒我 */
    { tui_xia_le_opus, sizeof(tui_xia_le_opus) },                        /* 6: 退下了 */
    { wang_luo_yi_chang_opus, sizeof(wang_luo_yi_chang_opus) },          /* 7: 网络异常 */
    { shang_dian_ti_shi_opus, sizeof(shang_dian_ti_shi_opus) },          /* 8: 上电提示音 */
    { 0, 0 },                                                            /* 9: 未使用（旧验证码） */
    { 0, 0 },                                                            /* 10: 未使用 */
    { 0, 0 },                                                            /* 11: 未使用 */
    { 0, 0 },                                                            /* 12: 未使用 */
    { 0, 0 },                                                            /* 13: 未使用 */
    { 0, 0 },                                                            /* 14: 未使用 */
    { 0, 0 },                                                            /* 15: 未使用 */
    { 0, 0 },                                                            /* 16: 未使用 */
    { 0, 0 },                                                            /* 17: 未使用 */
    { 0, 0 },                                                            /* 18: 未使用 */
    { 0, 0 },                                                            /* 19: 未使用 */
    { kai_shi_pei_wang_lian_jie_re_dian_opus,
      sizeof(kai_shi_pei_wang_lian_jie_re_dian_opus) },                  /* 20: 开始配网，请连接设备热点 */
    { lian_wang_shi_bai_opus, sizeof(lian_wang_shi_bai_opus) },          /* 21: 联网失败 */
    { updatting_please_wait_opus, sizeof(updatting_please_wait_opus) },  /* 22 */
    { update_success_opus, sizeof(update_success_opus) },                /* 23 */
    { update_fail_opus, sizeof(update_fail_opus) },                      /* 24 */
    { Turn_on_continuous_conversation_mode_opus, sizeof(Turn_on_continuous_conversation_mode_opus) },    /* 25 */
    { Turn_off_continuous_conversation_mode_opus, sizeof(Turn_off_continuous_conversation_mode_opus) },  /* 26 */
#if AXK_VOIC_HAS_QING_CHU_LI
    { lian_wang_shi_bai_qing_chu_li_opus, sizeof(lian_wang_shi_bai_qing_chu_li_opus) },  /* 27: 联网失败，请处理 */
#else
    { lian_wang_shi_bai_opus, sizeof(lian_wang_shi_bai_opus) },   /* 27: 本角色无"请处理"音频，退化为"联网失败" */
#endif
    { ji_huo_cheng_gong_ke_yi_liao_tian_opus,
      sizeof(ji_huo_cheng_gong_ke_yi_liao_tian_opus) },                  /* 28: 激活成功，可以开始聊天了 */
    { ji_huo_shi_bai_jian_cha_pei_zhi_opus,
      sizeof(ji_huo_shi_bai_jian_cha_pei_zhi_opus) },                    /* 29: 激活失败，请检查配置 */
    { reply_30_hao_de_yi_da_kai, sizeof(reply_30_hao_de_yi_da_kai) },    /* 30: 好的，已打开 */
    { reply_31_hao_de_yi_guan_bi, sizeof(reply_31_hao_de_yi_guan_bi) },  /* 31: 好的，已关闭 */
    { reply_32_hao_de_yi_diao_gao, sizeof(reply_32_hao_de_yi_diao_gao) },/* 32: 好的，已调高 */
    { reply_33_hao_de_yi_diao_di, sizeof(reply_33_hao_de_yi_diao_di) },  /* 33: 好的，已调低 */
    { reply_34_hao_de_yi_qie_huan, sizeof(reply_34_hao_de_yi_qie_huan) },/* 34: 好的，已切换 */
    { reply_35_hao_de_yi_kai_shi_qing_sao,
      sizeof(reply_35_hao_de_yi_kai_shi_qing_sao) },                     /* 35: 好的，已开始清扫 */
    { reply_36_hao_de_yi_ting_zhi_qing_sao,
      sizeof(reply_36_hao_de_yi_ting_zhi_qing_sao) },                    /* 36: 好的，已停止清扫 */
    { reply_37_hao_de_kai_shi_bo_fang,
      sizeof(reply_37_hao_de_kai_shi_bo_fang) },                         /* 37: 好的，开始播放 */
    { reply_38_hao_de_yi_zan_ting, sizeof(reply_38_hao_de_yi_zan_ting) },/* 38: 好的，已暂停 */
    { reply_39_hao_de_xia_yi_shou, sizeof(reply_39_hao_de_xia_yi_shou) },/* 39: 好的，下一首 */
    { reply_40_hao_de_shang_yi_shou, sizeof(reply_40_hao_de_shang_yi_shou) }, /* 40: 好的，上一首 */
    { reply_41_hao_de_yi_kai_shi_qing_xi,
      sizeof(reply_41_hao_de_yi_kai_shi_qing_xi) },                      /* 41: 好的，已开始清洗 */
    { reply_42_hao_de_zheng_zai_chong_shui,
      sizeof(reply_42_hao_de_zheng_zai_chong_shui) },                    /* 42: 好的，正在冲水 */
    { reply_43_hao_de_yi_kai_shi_hong_gan,
      sizeof(reply_43_hao_de_yi_kai_shi_hong_gan) },                     /* 43: 好的，已开始烘干 */
    { reply_44_hao_de_yi_ting_zhi_qing_xi,
      sizeof(reply_44_hao_de_yi_ting_zhi_qing_xi) },                     /* 44: 好的，已停止清洗 */
    { reply_45_she_bei_pei_wang_zhong,
      sizeof(reply_45_she_bei_pei_wang_zhong) },                         /* 45: 设备配网中，请先完成配网哦 */
    { reply_46_cao_zuo_shi_bai,
      sizeof(reply_46_cao_zuo_shi_bai) },                                /* 46: 操作失败 */
    { factory_need_prov_opus,
      sizeof(factory_need_prov_opus) },                                  /* 47: 请先完成配网 */
    { factory_starting_opus,
      sizeof(factory_starting_opus) },                                   /* 48: 恢复出厂中，请勿断电 */
    { factory_done_opus,
      sizeof(factory_done_opus) },                                       /* 49: 已恢复出厂 */
    { factory_fail_opus,
      sizeof(factory_fail_opus) },                                       /* 50: 恢复出厂失败 */
};

/* 由 led.c 实现：初始化 WO/WS2812 并订阅语音命令事件 */
void axk_ws2812_init(void);

/**
 * @brief 芯片参考配置初始化：注入系统语音资源表并初始化状态指示灯。
 */
int axk_chip_init(void)
{
    axk_audio_set_voic_table(s_sys_voic_table,
                             (int)(sizeof(s_sys_voic_table) /
                                   sizeof(s_sys_voic_table[0])));
    axk_ws2812_init();
    return 0;
}
