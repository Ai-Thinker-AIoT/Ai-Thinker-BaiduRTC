/**
 * @file      led.c
 * @brief     BL616CL 参考配置：WS2812 灯链控制实现
 * @author    Master-Yang
 * @date      2026-09-15
 * @version   1.1.0
 *
 * 状态指示灯接底板网络 SPKLED（M64P GPIO23 / M64L GPIO21）。在
 * AiPi-PalChatV3-IoT 扩展板上该网络是 8 颗 WS2812 链的数据线。
 *
 * WS2812 只能单向写：要更新第 N 颗，必须把 0..N 的数据一起发出去，
 * N 之后的像素会保持原锁存状态。因此本文件维护一份 8 像素影子状态，
 * 语音控制某设备时只发到该设备对应像素为止；切到 M64 时 CH32 会先
 * 用 `led-state <mask>` 把屏幕上的 8 个开关状态同步过来。
 */

#include <stdint.h>
#include <string.h>

#include <FreeRTOS.h>
#include <semphr.h>

#include "axk_hw_cfg.h"
#include "axk_event.h"
#include "axk_voice_cmd.h"
#include "axk_pal/axk_pal_gpio.h"
#include "bflb_mtimer.h"
#include "bflb_wo.h"
#include "led.h"

/* SDK console 输出（ABI：定义于 SDK debug.c，勿改名） */
extern int printf_at(const char *fmt, ...);

#define AXK_LED_COUNT       8
#define AXK_LED_BITS        (AXK_LED_COUNT * 24)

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

/* 逻辑设备（屏幕索引） -> WS2812 链上像素序号 */
static const uint8_t s_dev_to_pixel[AXK_LED_COUNT] =
{
    0, 1, 2, 3, 7, 6, 5, 4
};

/* WS2812 链上像素序号 -> 逻辑设备（上表的反表，正好自反） */
static const uint8_t s_pixel_to_dev[AXK_LED_COUNT] =
{
    0, 1, 2, 3, 7, 6, 5, 4
};

/* 设备颜色，与 CH32 主界面/灯服务一致 */
static const uint8_t s_led_rgb[AXK_LED_COUNT][3] =
{
    { 8, 0, 0 },    /* 灯 */
    { 8, 2, 0 },    /* 风扇 */
    { 8, 6, 0 },    /* 窗帘 */
    { 0, 8, 2 },    /* 门锁 */
    { 0, 3, 8 },    /* 电视 */
    { 8, 0, 2 },    /* 扫地机 */
    { 5, 0, 8 },    /* 插座 */
    { 8, 8, 8 },    /* 马桶 */
};

static const char *const s_tool_names[AXK_LED_COUNT] =
{
    "light", "fan", "curtain", "door_lock",
    "tv", "robot_vacuum", "socket", "toilet"
};

static struct bflb_device_s *s_wo;
static int s_led_init_done = 0;
static SemaphoreHandle_t s_led_lock;
static uint8_t s_pixel_on[AXK_LED_COUNT];
static uint8_t s_level = 8;     /* 0..16，与 CH32 的 RGB 亮度设置一致 */
static uint16_t s_bits[AXK_LED_BITS];

/**
 * @brief 判断动作是开还是关。
 *
 * @param[in]  action  动作名
 * @param[out] on      1=开，0=关
 * @return 1=动作可识别，0=不支持
 */
static uint8_t led_action_to_state(const char *action, uint8_t *on)
{
    if ((strcmp(action, "on") == 0) || (strcmp(action, "open") == 0) ||
        (strcmp(action, "start") == 0) || (strcmp(action, "seat_open") == 0)) {
        *on = 1U;
        return 1;
    }

    if ((strcmp(action, "off") == 0) || (strcmp(action, "close") == 0) ||
        (strcmp(action, "stop") == 0) || (strcmp(action, "seat_close") == 0)) {
        *on = 0U;
        return 1;
    }

    return 0;
}

/**
 * @brief 工具名 -> 逻辑设备索引。
 *
 * @param[in] tool  工具名
 * @return 0..7；未知返回 -1
 */
static int8_t led_tool_to_dev(const char *tool)
{
    uint8_t i;

    for (i = 0; i < AXK_LED_COUNT; i++) {
        if (strcmp(tool, s_tool_names[i]) == 0) {
            return (int8_t)i;
        }
    }

    return -1;
}

/**
 * @brief 发送 0..last_pixel 的 WS2812 数据，后面的像素保持不变。
 *
 * @param[in] last_pixel  最后一颗要更新的链上像素序号
 */
static void led_send_prefix(uint8_t last_pixel)
{
    uint16_t bit = (uint16_t)(1U << (AXK_HW_PIN_LED_STATUS % 16));
    uint16_t n = 0;
    uint8_t p;
    uint8_t j;

    for (p = 0; p <= last_pixel; p++) {
        uint8_t dev = s_pixel_to_dev[p];
        uint32_t rgb = 0;

        if (s_pixel_on[p]) {
            uint8_t r = (uint8_t)(((uint16_t)s_led_rgb[dev][0] * s_level) / 16U);
            uint8_t g = (uint8_t)(((uint16_t)s_led_rgb[dev][1] * s_level) / 16U);
            uint8_t b = (uint8_t)(((uint16_t)s_led_rgb[dev][2] * s_level) / 16U);

            rgb = ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
        }

        /* WS2812 字节序为 G、R、B */
        for (j = 0; j < 8; j++) {
            s_bits[n++] = ((rgb >> (15 - j)) & 1U) ? bit : 0U;
        }
        for (j = 0; j < 8; j++) {
            s_bits[n++] = ((rgb >> (23 - j)) & 1U) ? bit : 0U;
        }
        for (j = 0; j < 8; j++) {
            s_bits[n++] = ((rgb >> (7 - j)) & 1U) ? bit : 0U;
        }
    }

    (void)bflb_wo_push_fifo(s_wo, s_bits, n);
    bflb_mtimer_delay_us(400);
}

/**
 * @brief 把设备状态同步给 CH32；只在 M64 本地路径（mcp-mode 0）时上报。
 *
 * @param[in] dev  逻辑设备索引
 * @param[in] on   1=开，0=关
 */
static void led_notify(uint8_t dev, uint8_t on)
{
    if (axk_voice_path_get() != AXK_VOICE_PATH_LOCAL) {
        return;
    }

    printf_at("{\"role\":\"AI board\",\"msgType\":\"device_status\","
              "\"tools\":\"%s\",\"data\":\"%s\"}\r\n",
              s_tool_names[dev], on ? "on" : "off");
}

/**
 * @brief 短促蜂鸣反馈，与 CH32 的 2.7 kHz / 40 ms 提示音一致。
 *
 * 蜂鸣器经 U5 接到 M64 IO22，只在 M64 本地路径下响。
 */
static void led_beep_feedback(void)
{
    uint16_t i;

    if (axk_voice_path_get() != AXK_VOICE_PATH_LOCAL) {
        return;
    }

    for (i = 0; i < 100U; i++) {
        axk_pal_gpio_set(AXK_HW_PIN_BEEP, 1);
        bflb_mtimer_delay_us(185);
        axk_pal_gpio_set(AXK_HW_PIN_BEEP, 0);
        bflb_mtimer_delay_us(185);
    }
}

/**
 * @brief 语音命令事件：本机接管时驱动对应 WS2812 像素并同步 CH32。
 */
static void led_voice_evt_cb(axk_event_id_t id, const void *payload, void *arg)
{
    const axk_event_voice_cmd_t *e = (const axk_event_voice_cmd_t *)payload;
    uint8_t on;
    int8_t dev;

    (void)id;
    (void)arg;

    if (e == NULL || e->tool == NULL || e->action == NULL) {
        return;
    }

    dev = led_tool_to_dev(e->tool);
    if (dev < 0) {
        return;
    }
    if (!led_action_to_state(e->action, &on)) {
        return;
    }

    if (axk_led_set_device((uint8_t)dev, on)) {
        led_beep_feedback();
    }
}

/**
 * @brief 初始化 WO 外设、灯链控制锁和语音事件订阅。
 */
void axk_ws2812_init(void)
{
    if (!s_led_init_done) {
        s_led_lock = xSemaphoreCreateMutex();
        axk_pal_gpio_init(AXK_HW_PIN_BEEP, AXK_GPIO_DIR_OUTPUT);
        axk_pal_gpio_set(AXK_HW_PIN_BEEP, 0);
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
 * @brief 设置一个设备的开关，更新到灯链并上报 CH32。
 *
 * @param[in] dev  逻辑设备索引 0..7
 * @param[in] on   1=开，0=关
 */
uint8_t axk_led_set_device(uint8_t dev, uint8_t on)
{
    uint8_t pixel;
    uint8_t changed;

    if (dev >= AXK_LED_COUNT) {
        return 0;
    }

    axk_ws2812_init();
    if (s_wo == NULL) {
        return 0;
    }

    if (s_led_lock != NULL) {
        (void)xSemaphoreTake(s_led_lock, portMAX_DELAY);
    }

    pixel = s_dev_to_pixel[dev];
    changed = (s_pixel_on[pixel] != (on ? 1U : 0U)) ? 1U : 0U;

    if (changed) {
        bflb_wo_pin_init(s_wo, AXK_HW_PIN_LED_STATUS, WO_MODE_WRITE);
        s_pixel_on[pixel] = on ? 1U : 0U;
        led_send_prefix(pixel);
        led_notify(dev, on ? 1U : 0U);
    }

    if (s_led_lock != NULL) {
        (void)xSemaphoreGive(s_led_lock);
    }

    return changed;
}

/**
 * @brief 用 8 位掩码和亮度初始化影子状态（CH32 切到 M64 时下发）。
 *
 * @param[in] mask   bit0..bit7 对应 灯/风扇/窗帘/门锁/电视/扫地机/插座/马桶
 * @param[in] level  亮度 0..16，按 level/16 缩放颜色
 */
void axk_led_set_mask(uint8_t mask, uint8_t level)
{
    uint8_t dev;

    axk_ws2812_init();
    if (s_wo == NULL) {
        return;
    }

    if (s_led_lock != NULL) {
        (void)xSemaphoreTake(s_led_lock, portMAX_DELAY);
    }

    s_level = (level > 16U) ? 16U : level;

    for (dev = 0; dev < AXK_LED_COUNT; dev++) {
        s_pixel_on[s_dev_to_pixel[dev]] = ((mask >> dev) & 1U) ? 1U : 0U;
    }

    /* 整链重发一次，保证物理灯与屏幕状态一致 */
    bflb_wo_pin_init(s_wo, AXK_HW_PIN_LED_STATUS, WO_MODE_WRITE);
    led_send_prefix(AXK_LED_COUNT - 1U);

    if (s_led_lock != NULL) {
        (void)xSemaphoreGive(s_led_lock);
    }
}

/**
 * @brief 点亮“灯”（兼容旧接口）。
 */
void axk_ws2812_on(void)
{
    axk_led_set_device(0U, 1U);
}

/**
 * @brief 熄灭“灯”（兼容旧接口）。
 */
void axk_ws2812_off(void)
{
    axk_led_set_device(0U, 0U);
}
