/**
 * @file      axk_chip.c
 * @brief     BL602 参考配置：初始化实现
 * @author    Master-Yang
 * @date      2026-08-24
 * @version   1.0.0
 *
 * 当前职责：向核心库注入 29 段系统语音资源表（index 1-29，9~19 为空槽）。
 */

#include "axk_chip.h"
#include "axk_voic_cfg.h"
#include "axk_rtc_audio.h"
#include "axk_hw_cfg.h"
#include "axk_pal/axk_pal_gpio.h"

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
    { pei_wang_mo_shi_opus, sizeof(pei_wang_mo_shi_opus) },              /* 20: 配网模式（小程序配网） */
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
};

/**
 * @brief 芯片参考配置初始化：注入系统语音资源表并初始化状态 LED。
 */
int axk_chip_init(void)
{
    axk_audio_set_voic_table(s_sys_voic_table,
                             (int)(sizeof(s_sys_voic_table) /
                                   sizeof(s_sys_voic_table[0])));
    /* 状态 LED（输出模式） */
    axk_pal_gpio_init(AXK_HW_PIN_LED_STATUS, AXK_GPIO_DIR_OUTPUT);
    return 0;
}
