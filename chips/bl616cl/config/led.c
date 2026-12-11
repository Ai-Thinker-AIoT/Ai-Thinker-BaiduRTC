/**
 * @file      led.c
 * @brief     BL616CL 参考配置：状态灯 / WS2812 灯链控制实现
 * @author    Master-Yang
 * @date      2026-09-15
 * @version   1.0.0
 *
 * 状态指示灯接底板网络 SPKLED（M64P GPIO23 / M64L GPIO21）。在
 * AiPi-PalChatV3-IoT 扩展板上该网络是 WS2812 链的数据线，链首像素对应
 * 屏幕上的“灯”。本文件用 WO 外设发送 1 颗像素的数据，只更新链首，
 * 其余 7 颗保持原状态；控制权在 M64 侧时通过串口把灯状态同步给 CH32。
 */

#include <stdint.h>
#include <string.h>

#include <FreeRTOS.h>
#include <semphr.h>

#include "axk_hw_cfg.h"
#include "axk_event.h"
#include "axk_voice_cmd.h"
#include "bflb_mtimer.h"
#include "bflb_wo.h"

/* SDK console 输出（ABI：定义于 SDK debug.c，勿改名） */
extern int printf_at(const char *fmt, ...);

/* WO 时钟 40 MHz，50 个计数 = 1.25 us = 800 kHz；
 * code0 高 16 拍（0.4 us），code1 高 34 拍（0.85 us）。 */
static struct bflb_wo_cfg_s s_wo_cfg = {
    .code_total_cnt = 50,
    .code0_first_cnt = 16,
    .code1_first_cnt = 34,
    .code0_first_level = 1,
    .code1_first_level = 1,
    .idle_level = 0,
    .fifo_threshold = 64,
    .mode = WO_MODE_WRITE,
};

static struct bflb_device_s *s_wo;
static int s_led_init_done = 0;
static SemaphoreHandle_t s_led_lock;

void axk_ws2812_on(void);
void axk_ws2812_off(void);

/**
 * @brief 语音命令事件：本机接管灯时驱动 WS2812，并把状态同步给 CH32。
 */
static void led_voice_evt_cb(axk_event_id_t id, const void *payload, void *arg)
{
    const axk_event_voice_cmd_t *e = (const axk_event_voice_cmd_t *)payload;

    (void)id;
    (void)arg;

    if (e == NULL || e->tool == NULL || e->action == NULL) {
        return;
    }
    if (strcmp(e->tool, "light") != 0) {
        return;
    }

    if (strcmp(e->action, "on") == 0) {
        axk_ws2812_on();
    } else if (strcmp(e->action, "off") == 0) {
        axk_ws2812_off();
    }
}

/**
 * @brief 初始化 WO 外设、灯链控制锁和语音事件订阅。
 */
void axk_ws2812_init(void)
{
    if (!s_led_init_done) {
        s_led_lock = xSemaphoreCreateMutex();
        (void)axk_event_subscribe(AXK_EVENT_VOICE_CMD, led_voice_evt_cb, NULL);
        s_led_init_done = 1;
    }

    /* WO 设备由 SDK 注册；若初始化时还没就绪，首次控制时再取一次 */
    if (s_wo == NULL) {
        s_wo = bflb_device_get_by_name("wo");
        if (s_wo != NULL) {
            bflb_wo_init(s_wo, &s_wo_cfg);
            bflb_wo_pin_init(s_wo, AXK_HW_PIN_LED_STATUS, WO_MODE_WRITE);
        }
    }
}

/**
 * @brief 发送链首 1 颗像素的 RGB 数据。
 *
 * WS2812 链只收到前 24 bit，链首更新后其余像素保持原锁存状态。
 *
 * @param[in] r  红色分量
 * @param[in] g  绿色分量
 * @param[in] b  蓝色分量
 */
static void ws2812_send_lamp(uint8_t r, uint8_t g, uint8_t b)
{
    uint16_t data[24];
    uint32_t rgb = ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
    uint16_t bit = (uint16_t)(1U << (AXK_HW_PIN_LED_STATUS % 16));
    uint8_t j;

    /* WS2812 字节序为 G、R、B */
    for (j = 0; j < 8; j++) {
        data[j] = ((rgb >> (15 - j)) & 1U) ? bit : 0U;
        data[j + 8] = ((rgb >> (23 - j)) & 1U) ? bit : 0U;
        data[j + 16] = ((rgb >> (7 - j)) & 1U) ? bit : 0U;
    }

    (void)bflb_wo_push_fifo(s_wo, data, 24U);
    bflb_mtimer_delay_us(100);
}

/**
 * @brief 把灯状态同步给 CH32；只在 M64 本地路径（mcp-mode 0）时上报。
 *
 * CH32 无法从 WS2812 数据线反读灯状态，必须由控制方主动上报。
 *
 * @param[in] on  1=开，0=关
 */
static void ws2812_notify(uint8_t on)
{
    if (axk_voice_path_get() != AXK_VOICE_PATH_LOCAL) {
        return;
    }

    printf_at("{\"role\":\"AI board\",\"msgType\":\"light_status\","
              "\"data\":\"%s\"}\r\n", on ? "on" : "off");
}

/**
 * @brief 点亮链首“灯”像素（红色，与 CH32 主界面灯色一致）。
 */
void axk_ws2812_on(void)
{
    axk_ws2812_init();
    if (s_wo == NULL) {
        return;
    }

    if (s_led_lock != NULL) {
        (void)xSemaphoreTake(s_led_lock, portMAX_DELAY);
    }
    bflb_wo_pin_init(s_wo, AXK_HW_PIN_LED_STATUS, WO_MODE_WRITE);
    ws2812_send_lamp(8, 0, 0);
    ws2812_notify(1);
    if (s_led_lock != NULL) {
        (void)xSemaphoreGive(s_led_lock);
    }
}

/**
 * @brief 熄灭链首“灯”像素。
 */
void axk_ws2812_off(void)
{
    axk_ws2812_init();
    if (s_wo == NULL) {
        return;
    }

    if (s_led_lock != NULL) {
        (void)xSemaphoreTake(s_led_lock, portMAX_DELAY);
    }
    bflb_wo_pin_init(s_wo, AXK_HW_PIN_LED_STATUS, WO_MODE_WRITE);
    ws2812_send_lamp(0, 0, 0);
    ws2812_notify(0);
    if (s_led_lock != NULL) {
        (void)xSemaphoreGive(s_led_lock);
    }
}
