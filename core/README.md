# core/ — 百度 RTC 可移植核心库

百度 RTC 大模型实时语音互动核心库：业务逻辑与平台抽象严格分离，
作为仓库中的 `core` 组件编译，换平台只需替换平台实现。

## 目录结构

```
core/
├── bouffalo.mk         ← 组件构建描述（BL602 SDK 组件制）
├── CMakeLists.txt      ← 组件构建描述（BL616CL CMake）
├── api/                ← 公开 API 头文件
│   ├── axk_config.h        全局配置（特性开关 / RTOS 类型 / 音频参数）
│   ├── axk_rtc_client.h    WebSocket 客户端 API
│   ├── axk_rtc_protocol.h  前缀协议解析器
│   ├── axk_rtc_volume.h    音量控制模块
│   ├── axk_rtc_audio.h     系统语音提示
│   ├── axk_websocket_client.h  WebSocket 客户端
│   └── axk_at_ringbuff.h  环形缓冲区
├── src/                ← 核心源码（平台无关）
│   ├── axk_rtc_protocol.c  协议解析
│   ├── axk_rtc_client.c    WebSocket 客户端 / 音频管道 / 对话状态机
│   ├── axk_rtc_volume.c    音量控制（Flash 持久化 + 硬件映射）
│   ├── axk_rtc_audio.c     系统语音播放
│   ├── axk_websocket_client.c  WebSocket 帧编解码
│   ├── axk_at_ringbuff.c  环形缓冲区
│   ├── axk_crypto_util.c   密钥派生
│   ├── axk_utf8.c          UTF-8 DFA 解码（WebSocket 负载校验）
│   └── axk_ws_common.c     通用工具
├── pal/api/            ← PAL 接口头文件（移植时参考）
│   └── axk_pal/            include 根（源码以 `axk_pal/...` 形式引用）
│       ├── axk_pal.h           聚合入口头文件
│       ├── axk_pal_task.h      任务/互斥锁/信号量/定时器/通知
│       ├── axk_pal_net.h       TCP 网络 (BSD socket)
│       ├── axk_pal_storage.h   KV 持久化存储
│       ├── axk_pal_crypto.h    AES-256 / SHA-256
│       ├── axk_pal_audio.h     音频播放 + 音量控制
│       ├── axk_pal_log.h       分级日志输出
│       ├── axk_pal_gpio.h      GPIO 控制
│       ├── axk_pal_wifi.h      WiFi MAC 获取
│       ├── axk_pal_wdt.h       看门狗
│       ├── axk_pal_battery.h   电池电压采样
│       ├── axk_pal_power.h     低功耗契约（睡眠档位与唤醒源由芯片层实现）
│       ├── axk_pal_diag.h      诊断打点（平台诊断区读写）
│       ├── axk_pal_volume_type.h 类型安全音量 newtype
│       ├── axk_pal_contract.h    返回值契约宏
│       └── axk_pal_platform_check.h 编译期平台校验
├── port/               ← 平台移植实现（换平台 = 换此目录）
│   ├── bl602/               BL602 + FreeRTOS + lwIP + EasyFlash + VB6824
│   │   ├── axk_pal_task.c
│   │   ├── axk_pal_net.c
│   │   ├── axk_pal_crypto.c
│   │   ├── axk_pal_audio.c
│   │   ├── axk_pal_log.c
│   │   ├── axk_pal_storage.c
│   │   ├── axk_pal_gpio.c
│   │   ├── axk_pal_wifi.c
│   │   ├── axk_pal_wdt.c
│   │   ├── axk_pal_battery.c
│   │   └── axk_pal_diag.c
│   └── bl616cl/             BL616CL + FreeRTOS + lwIP + EasyFlash
│       ├── axk_pal_task.c
│       ├── axk_pal_net.c
│       ├── axk_pal_crypto.c
│       ├── axk_pal_audio.c
│       ├── axk_pal_log.c
│       ├── axk_pal_storage.c
│       ├── axk_pal_gpio.c
│       ├── axk_pal_wifi.c
│       ├── axk_pal_wdt.c
│       ├── axk_pal_battery.c
│       └── axk_pal_diag.c
├── internal/           ← 内部头文件（应用层不应引用）
│   ├── axk_rtc_volume_internal.h
│   ├── axk_crypto_util.h
│   ├── axk_rtc_voic_config.h
│   ├── axk_ws_common.h
│   ├── axk_utf8.h
├── tests/              ← 主机端单元测试（不参与固件编译）
│   ├── test_contract.c      契约宏测试
│   ├── test_volume_type.c   音量类型测试
│   ├── test_voice_action.c  语音动作命令测试
│   ├── test_wifi_fsm.c      Wi-Fi 状态机测试
│   ├── test_main.c          测试入口
│   └── Makefile             make run 一键执行
└── README.md
```

## 快速接入

### 1. 构建集成

本仓库中，BL602 由芯片构建胶水（`chips/bl602/build/Makefile`）通过
`INCLUDE_COMPONENTS += core` 注册，`core/bouffalo.mk` 导出 `api/`、`pal/api/`、
`internal/` 头文件路径；BL616CL 由 `chips/bl616cl/build/CMakeLists.txt`
`add_subdirectory(core)` 注册，`core/CMakeLists.txt` 以
`sdk_generate_library(core)` 生成组件并导出同名头文件路径。
独立使用时按对应构建方式注册组件即可。

### 2. 添加编译配置

在固件顶层 `Makefile` 或 `CFLAGS` 中：

```makefile
CFLAGS += -DAXK_USE_METHOD_2=1 -DAXK_RTOS_TYPE=AXK_RTOS_FREERTOS
```

### 3. 应用层使用

```c
#include "axk_rtc_client.h"
#include "axk_rtc_volume.h"

/* 方式二（AXK_USE_METHOD_2=1）：AK/SK */
static const axk_rtc_config_t cfg = {
    .app_id      = "your_app_id",
    .license_key = "your_license_key",
    .ak          = "your_access_key",
    .sk          = "your_secret_key",
};

void app_init(void) {
    axk_client_init();
    axk_volume_apply();
    axk_client_connect(&cfg, get_device_mac());
}
```

> 方式一（`AXK_USE_METHOD_2=0`）则用 `instance_id` + `token` 字段替代 `ak`/`sk`。

## 运行测试

```bash
cd tests && make run
# === AXK Contract Tests ===
#   AXK_RET_CHECK(0) ... PASS
#   ...
# === AXK Volume Type Tests ===
#   PASS: AXK_PCT(80).pct == 80
#   ...
# === Results: PASS (0 failures) ===
```

## 移植到新平台

1. **复制 PAL 接口**：`core/pal/api/` 中的接口头文件是契约，保持不变
2. **实现 PAL**：在 `core/port/<your_platform>/` 中实现至少 5 个必需模块（task/net/crypto/audio/log）
3. **修改 bouffalo.mk**：`COMPONENT_SRCDIRS += port/your_platform`
4. **配置 axk_config.h**：调整 `api/axk_config.h` 中的 RTOS 类型、内存参数
5. **注入语音资源**：调用 `axk_audio_set_voic_table()` 注入产品语音提示表（见下）

具体实现参考 `core/port/bl602/` 与 `core/port/bl616cl/` 中的平台文件。

### 语音提示表注入

系统语音提示（"我在这里"、"开始配网"等）是产品特定资源，核心库不内置。
集成方在初始化时注入语音表：

```c
#include "axk_rtc_audio.h"

static const axk_voic_entry_t voic_table[] = {
    { wo_zai_opus, sizeof(wo_zai_opus) },            /* index 1 */
    { kai_shi_pei_wang_opus, sizeof(kai_shi_pei_wang_opus) },  /* index 2 */
    /* ... 按产品语音资源补齐 ... */
};

void app_init(void) {
    axk_audio_set_voic_table(voic_table,
                             sizeof(voic_table) / sizeof(voic_table[0]));
    /* ... */
}
```

`axk_voic_entry_t` 含 `data`（Opus 帧数据）与 `len`（字节长度），核心库按
index（1..N）查表播放，帧长约定 40 字节（20ms @ 16kHz 单声道）。

## 移植 FAQ

### 构建

**Q: 编译报 `AXK_USE_METHOD_2 is not defined`**

检查 CFLAGS 中是否添加了 `-DAXK_USE_METHOD_2=1 -DAXK_RTOS_TYPE=AXK_RTOS_FREERTOS`。

### 崩溃 / 内存

**Q: 断连或重启后 crash (Load access fault)**

`close(fd)` 前没停止读线程。必须先 `shutdown(fd, SHUT_RD)` 解除阻塞，再 `close(fd)`。所有超时/异常路径也要停读线程。

**Q: 运行后堆耗尽 (OOM)**

常见两个原因：① WebSocket 分片被打断时 `frag_buf` 未释放；② FreeRTOS 堆小于 80KB。增大 `configTOTAL_HEAP_SIZE`。

### 音频

**Q: TTS 播放有明显卡顿和加速**

`play_task` 的 `vTaskDelayUntil()` 被降级为 `axk_task_delay_ms()`。必须保留绝对时间基准的精准延时。

**Q: 新对话开始后声音撕裂**

两个 `play_task` 同时运行。启动新任务前必须先通知旧任务退出（`ulTaskNotifyTake`）。

### 状态机

**Q: 对话卡在"思考中"不恢复**

THINKING 状态没有超时保护。添加 15s 超时定时器，到期强制回 IDLE。

### 日志

**Q: hiwater=0 / min_heap=0 显示正常**

硬编码假数据。改为 `uxTaskGetStackHighWaterMark(NULL)` 和 `xPortGetMinimumEverFreeHeapSize()` 实际测量。

**Q: [I] 日志前缀消失**

`axk_pal_log` 使用 va_list 跨编译单元传递在 BL602 上不一致。改为宏内联 `printf + fflush`。

## 编码规范

- 统一 `axk_` 前缀（API 函数、PAL 头文件、源文件）
- 4 空格缩进，禁止 Tab
- 文件头包含 Doxygen 署名（`@file/@author/@date/@version`）
- 编译期平台校验：`axk_pal_platform_check.h` 拦截未配置的宏
- 契约宏：`axk_pal_contract.h` 对关键错误路径做 `_Static_assert`
