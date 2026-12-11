/**
 * @file      axk_hw_cfg.h
 * @brief     BL616CL 参考配置：硬件信号定义
 * @author    Master-Yang
 * @date      2026-09-11
 * @version   1.1.0
 *
 * 统一硬件信号名称：所有 GPIO / UART 引脚定义集中于此，
 * 禁止在各源文件中散写硬编码引脚号。
 *
 * 取值依据：AiPi-PalChatV3 GPIO 配置表、Ai-M64P-32S / Ai-M64L-32S 规格书；
 * 底板走线以配置表为准。当前底板配置：语音串口 IO12/IO13、电池 ADC IO4、
 * 电池使能 IO18、USB 通路选择 IO19、电源状态检测 IO1。
 */

#ifndef AXK_HW_CFG_H
#define AXK_HW_CFG_H

/* 控制台串口：UART0，GPIO34(TX) / GPIO35(RX)，115200 8N1（取值与 CONFIG_CONSOLE_UART_BAUDRATE 一致） */
#define AXK_HW_UART_CONSOLE_ID     0
#define AXK_HW_UART_CONSOLE_TX_PIN 34
#define AXK_HW_UART_CONSOLE_RX_PIN 35
#define AXK_HW_UART_CONSOLE_BAUDRATE 115200

/* 下载模式配置脚：上电瞬间高电平进入烧录模式（Bootstrap） */
#define AXK_HW_PIN_BOOTSTRAP       36

/* 板级分支：当前发布使用 M64P；AXK_BOARD_M64L 只覆盖模块板载状态灯与型号字符串，
 * 其余引脚由底板配置表决定，两种模组通用。 */

/* 语音模组串口：UART1，接 7014 语音模组（PC7/PC6），2 Mbps。
 * 底板走线：IO12（CN2 第 11 脚）→ 7014 PC7（TX），IO13（CN2 第 13 脚）→ 7014 PC6（RX）。 */
#define AXK_HW_UART_VB6824_ID       1
#define AXK_HW_UART_VB6824_TX_PIN   12
#define AXK_HW_UART_VB6824_RX_PIN   13
#define AXK_HW_UART_VB6824_CTS_PIN  255
#define AXK_HW_UART_VB6824_RTS_PIN  255
#define AXK_HW_UART_VB6824_BAUDRATE 2000000

/* 状态指示灯：模块板载 LED，高电平亮、低电平灭。
 * M64P 为 IO23（CN2 第 26 脚）；M64L 为 IO21（CN2 第 41 脚）。底板未占用该网络。 */
#ifdef AXK_BOARD_M64L
#define AXK_HW_PIN_LED_STATUS       21
#else
#define AXK_HW_PIN_LED_STATUS       23
#endif

/* 电池电压检测：分压节点 BAT_ADC 接模组 ADC 引脚，IO4（CN2 第 7 脚，ADC_CH4）。
 * IO4 与模组内部 32.768kHz 晶振输入共用：带内置 32K 的模组 IO4 为 NC，需按模组版本确认。 */
#define AXK_HW_PIN_BAT_ADC          4

/* 电池检测使能：高电平打开分压通路（R43 1 kΩ 接 Q3 基极），IO18（CN2 第 25 脚）。
 * 基极没有大阻值串阻时按最弱驱动档输出。 */
#define AXK_HW_PIN_BAT_ADC_EN       18

/* 分压比：R40 = R41 = 10 kΩ，BAT_ADC = VBAT / 2 */
#define AXK_HW_BAT_ADC_DIVIDER      2

/* USB 通路选择：IO19（CN2 第 27 脚）驱动 U1 的 S，决定 D± 走 Type-C 还是摄像头口。
 * R39 100 kΩ 下拉，默认走 Type-C。当前固件不驱动，只登记引脚。 */
#define AXK_HW_PIN_USB_SEL          19

/* 电源状态检测：IO1（CN2 第 4 脚）读 TPS2116 的 ST 输出，USB 供电时为高。
 * R9 100 kΩ 上拉到 VIN5V。当前固件不采集，只登记引脚。 */
#define AXK_HW_PIN_PWR_SRC          1

/* WS2812 RGB 数据：扩展板网络 M64_RGB，IO17（CN1 第 24 脚）。
 * 与 M64P 状态灯 IO23 分开，避免 OTA/状态灯闪灯时干扰 WS2812 数据。 */
#define AXK_HW_PIN_RGB              17

/* 蜂鸣器：扩展板网络 M64_BEEP，IO22（CN1 第 12 脚），经 U5 → Q2 驱动。
 * 只在 CH/M64 拨到 M64 侧时有效；CH32 侧由其 PB9 驱动同一蜂鸣器。 */
#define AXK_HW_PIN_BEEP             22

/* 扩展 I2C0：SHT30 温湿度传感器。
 * 扩展板走线：SDA=IO15（CN1-28）、SCL=IO16（CN1-26）。
 * IO13 是 7014 语音串口 RX，不能挪作 SHT30 SDA；IO12/IO13 保留给 7014。
 * 官方例程的 IO11(SDA)/IO14(SCL) 仅作备用接法。 */
#define AXK_HW_I2C0_PORT            0
#define AXK_HW_I2C0_SDA_PIN         15
#define AXK_HW_I2C0_SCL_PIN         16
#define AXK_HW_I2C0_SPEED_HZ        400000

/* 唤醒按键：按键接在网络 BOOT；该网络连接 IO36（Bootstrap），
 * 上电瞬间高电平进入烧录模式。IO36 模组脚默认 NC，走模组背部测试点。 */

#endif /* AXK_HW_CFG_H */
