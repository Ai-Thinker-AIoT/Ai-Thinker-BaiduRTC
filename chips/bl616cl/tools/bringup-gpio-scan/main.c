/**
 * @file      main.c
 * @brief     BL616CL 引脚探针固件
 * @author    Master-Yang
 * @date      2026-09-11
 * @version   1.0.0
 *
 * 一次性取证工具：把候选焊盘逐一置为输入，分别在内部上拉、内部下拉下读取电平，
 * 再以固定周期打印引脚电平。用于判断底板上按键、指示灯等信号落在新模组的哪个焊盘。
 *
 * 使用方法：连同同目录 README.md 一起阅读；将本文件内容临时替换
 * `chips/bl616cl/build/main.c` 后烧录，取证完成后必须还原。
 */

#include <stdint.h>
#include <stdio.h>

#include "board.h"
#include "bflb_gpio.h"
#include "bflb_mtimer.h"

/* 控制台 UART0（GPIO34/35）与内部 Flash 复用脚（GPIO8-11）不参与扫描 */
#define AXK_PROBE_PIN_COUNT 11
#define AXK_PROBE_PREFIX    "[PROBE-GPIOSCAN] "
#define AXK_PROBE_PERIOD_MS 2000

static const uint8_t probe_pins[AXK_PROBE_PIN_COUNT] = {
    12, 13, 18, 19, 20, 21, 22, 23, 32, 33, 36,
};

static struct bflb_device_s *probe_gpio;

/**
 * @brief 打印上电初值：区分“悬空/被外部电阻固定/被外部驱动”三类焊盘。
 */
static void probe_boot_scan(void)
{
    uint8_t pin;
    bool with_pullup;
    bool with_pulldown;
    int i;

    probe_gpio = bflb_device_get_by_name("gpio");

    printf(AXK_PROBE_PREFIX "boot scan: up=level with internal pull-up, dn=level with internal pull-down\r\n");
    for (i = 0; i < AXK_PROBE_PIN_COUNT; i++) {
        pin = probe_pins[i];
        bflb_gpio_init(probe_gpio, pin, GPIO_INPUT | GPIO_PULLUP | GPIO_SMT_EN | GPIO_DRV_0);
        bflb_mtimer_delay_ms(2);
        with_pullup = bflb_gpio_read(probe_gpio, pin);
        bflb_gpio_init(probe_gpio, pin, GPIO_INPUT | GPIO_PULLDOWN | GPIO_SMT_EN | GPIO_DRV_0);
        bflb_mtimer_delay_ms(2);
        with_pulldown = bflb_gpio_read(probe_gpio, pin);
        printf(AXK_PROBE_PREFIX "gpio%-3u up=%d dn=%d\r\n",
               (unsigned int)pin, with_pullup ? 1 : 0, with_pulldown ? 1 : 0);
    }
    for (i = 0; i < AXK_PROBE_PIN_COUNT; i++) {
        bflb_gpio_init(probe_gpio, probe_pins[i], GPIO_INPUT | GPIO_PULLUP | GPIO_SMT_EN | GPIO_DRV_0);
    }
}

/**
 * @brief 周期打印候选拔盘电平，便于观察按键按下前后的变化。
 */
static void probe_dump(void)
{
    int i;

    printf(AXK_PROBE_PREFIX "level");
    for (i = 0; i < AXK_PROBE_PIN_COUNT; i++) {
        printf(" %u=%d", (unsigned int)probe_pins[i],
               bflb_gpio_read(probe_gpio, probe_pins[i]) ? 1 : 0);
    }
    printf("\r\n");
}

int main(void)
{
    board_init();

    printf("\r\n[AXK] BL616CL gpio probe\r\n");
    probe_boot_scan();

    while (1) {
        bflb_mtimer_delay_ms(AXK_PROBE_PERIOD_MS);
        probe_dump();
    }
}
