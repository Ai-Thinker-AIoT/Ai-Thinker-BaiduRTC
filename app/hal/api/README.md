# app/hal/api — 应用层 HAL 接口契约

定义 `app` 对硬件/操作系统的抽象接口（换芯片的边界）：

- `axk_hal_wifi.h` — 连接/扫描/事件/MAC/信号强度/IP
- `axk_hal_ble.h` — 广播/GATT/连接事件（配网用）
- `axk_hal_uart.h` — 串口 TX/RX/流控/命令锁/RX 活动查询（语音模组通道：BL602 为 VB6824，BL616CL 为 7014）
- `axk_hal_voice.h` — 板载语音器件：通信链路、器件控制（唤醒/工厂模式/流复位）
  与事件回调（上行音频帧、识别结果、串口唤醒）；音频通路（播放/停播/录音开关/
  音量）见 `core/pal/api/axk_pal/axk_pal_audio.h`
- `axk_hal_flash.h` — 分区/OTA 读写
- `axk_hal_boot.h` — 系统初始化/复位/启动信息
- `axk_hal_random.h` — 随机数

由 `chips/<chip>/hal/` 实现。

例外：`axk_hal_voice.h` 由器件层按芯片提供（BL602 为
`components/vb6824/axk_hal_voice_vb6824.c`，BL616CL 为
`chips/bl616cl/hal/axk_hal_voice_7014.c`）。语音器件是板级器件而非芯片外设，
换器件时只替换该实现文件，业务代码不变。
