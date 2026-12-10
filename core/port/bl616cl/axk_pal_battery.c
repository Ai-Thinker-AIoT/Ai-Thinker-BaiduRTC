/**
 * @file      axk_pal_battery.c
 * @brief     BL616CL 电池电压采样 PAL 实现。
 * @author    Master-Yang
 * @date      2026-11-11
 * @version   1.0.0
 *
 * 板级电路：BAT+ → Q2（PMOS 高边开关）→ R40/R41 分压 → BAT_ADC；
 * Q2 栅极由 R42 上拉到 BAT+，Q3 把栅极拉低。BAT_ADC_EN 为高时 Q2 导通，
 * 分压节点 = VBAT / 2；为低时 Q2 关断，分压器不耗电。
 *
 * 采样时序：EN 拉高 → 等待稳定 → 连续采样取平均 → EN 拉低。
 * EN 使用最弱驱动档，降低 Q3 基极没有串联电阻时的基极电流。
 */

#include "bflb_adc_v2.h"
#include "bflb_gpio.h"
#include "bflb_mtimer.h"

#include "axk_config.h"
#include "axk_hw_cfg.h"
#include "axk_pal/axk_pal_battery.h"

/* 单次转换等待上限：ADC 异常时避免卡死 */
#define AXK_BAT_ADC_TIMEOUT_MS 20

static struct bflb_device_s *s_adc;
static struct bflb_device_s *s_gpio;
static int s_inited;

// 引脚到 ADC 外部通道的映射：BL616CL 只有 12 个外部通道。
static int bat_pin_to_channel(uint8_t pin)
{
    if (pin <= 7) {
        return (int)pin;
    }

    switch (pin) {
        case 12:
            return 8;
        case 13:
            return 9;
        case 32:
            return 10;
        case 33:
            return 11;
        default:
            return -1;
    }
}

// 初始化 EN 引脚、ADC 引脚与 ADC 设备（只执行一次）。
static int bat_init(void)
{
    struct bflb_adc_config_s cfg = {
        .scan_conv_mode = false,
        .continuous_conv_mode = true,
        .differential_mode = false,
        .resolution = ADC_RESOLUTION_12B,
        .vref = ADC_VREF_INTERNAL_1P25,
    };

    if (bat_pin_to_channel(AXK_HW_PIN_BAT_ADC) < 0) {
        return -1;
    }

    s_gpio = bflb_device_get_by_name("gpio");
    s_adc = bflb_device_get_by_name(BFLB_NAME_ADC_V2_0);
    if (s_gpio == NULL || s_adc == NULL) {
        return -1;
    }

    /* EN 默认低：分压通路关闭；使用最弱驱动档 */
    bflb_gpio_init(s_gpio, AXK_HW_PIN_BAT_ADC_EN,
                   GPIO_OUTPUT | GPIO_PULLDOWN | GPIO_DRV_0);
    bflb_gpio_reset(s_gpio, AXK_HW_PIN_BAT_ADC_EN);

    /* ADC 引脚切模拟输入 */
    bflb_gpio_init(s_gpio, AXK_HW_PIN_BAT_ADC,
                   GPIO_ANALOG | GPIO_SMT_EN | GPIO_DRV_0);

    if (bflb_adc_init(s_adc, &cfg) < 0) {
        return -1;
    }

    s_inited = 1;
    return 0;
}

// 立即采样一次电池电压。
int axk_pal_battery_read_mv(uint32_t *adc_mv, uint32_t *bat_mv)
{
    struct bflb_adc_channel_s chan;
    struct bflb_adc_result_s result;
    uint32_t raw;
    uint32_t sum_mv = 0;
    uint32_t start_ms;
    uint32_t mv;
    int channel;
    int samples = 0;

    if (!s_inited && bat_init() != 0) {
        return -1;
    }

    channel = bat_pin_to_channel(AXK_HW_PIN_BAT_ADC);
    if (channel < 0) {
        return -1;
    }

    /* 打开分压通路，等待节点稳定 */
    bflb_gpio_set(s_gpio, AXK_HW_PIN_BAT_ADC_EN);
    bflb_mtimer_delay_ms(AXK_BAT_ADC_SETTLE_MS);

    chan.pos_chan = (uint8_t)channel;
    chan.neg_chan = ADC_EXTERNAL_CHANNEL_NULL;

    if (bflb_adc_channel_config_external(s_adc, &chan, 1) == 0) {
        bflb_adc_clear_fifo(s_adc);
        bflb_adc_start_conversion(s_adc);

        for (int i = 0; i < AXK_BAT_ADC_SAMPLES; i++) {
            start_ms = (uint32_t)bflb_mtimer_get_time_ms();
            while (bflb_adc_get_count(s_adc) == 0) {
                if ((uint32_t)bflb_mtimer_get_time_ms() - start_ms >= AXK_BAT_ADC_TIMEOUT_MS) {
                    break;
                }
            }
            if (bflb_adc_get_count(s_adc) == 0) {
                break;
            }

            raw = bflb_adc_read_raw(s_adc);
            bflb_adc_parse_result(s_adc, &raw, &result, 1);
            sum_mv += (uint32_t)result.millivolt;
            samples++;
        }

        bflb_adc_stop_conversion(s_adc);
        bflb_adc_clear_fifo(s_adc);
    }

    /* 无论成功失败都关闭分压通路 */
    bflb_gpio_reset(s_gpio, AXK_HW_PIN_BAT_ADC_EN);

    if (samples == 0) {
        return -1;
    }

    mv = sum_mv / (uint32_t)samples;
    if (adc_mv != NULL) {
        *adc_mv = mv;
    }
    if (bat_mv != NULL) {
        *bat_mv = mv * AXK_HW_BAT_ADC_DIVIDER;
    }

    return 0;
}
