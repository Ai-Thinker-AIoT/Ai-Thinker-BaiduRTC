# 开发环境搭建：从克隆到对话

本文面向第一次接触 `Ai-Thinker-BaiduRTC` 的开发者，覆盖安信可 AI-M64 和 AI-WB2
两个模组系列的编译、烧录、百度 RTC 参数写入、配网和首轮对话。

完成标志：串口出现 `BRTC_READY`，说唤醒词后设备能回答。

> 完成第 1 节前置条件后，文中的命令可直接复制执行。带 `<...>` 的值需要替换成
> 实际参数，串口和工具链路径按本机环境调整。

## 1. 准备

### 1.1 主机

- Ubuntu 22.04 或 24.04，物理机、虚拟机均可。
- 至少 30 GB 空闲磁盘。仓库、`chips/bl602/sdk`、`vendor/bouffalo_sdk` 和编译产物
  都会占用空间。
- 能访问 GitHub 和 SiFive 下载站。
- 当前用户在 `sudo` 组。

### 1.2 硬件与账号

- 一块 AI-M64 开发板（例如 Ai-M64P-32S），或一块 AI-WB2 开发板
  （例如 AI-WV01-32S）。
- 一根 USB 数据线，能同时提供串口和供电。
- 一台 2.4 GHz Wi-Fi 路由器和一部手机，用于配网。
- 百度 RTC 四项参数：`app_id`、`license_key`、`ak`、`sk`。
  没有这四项参数，编译、烧录和 Wi-Fi 配网仍能完成，但设备无法连上百度 RTC，
  也无法对话。

### 1.3 串口约定

- 控制台：`115200 8N1`，用于查看启动信息和发送文本命令。
- AI-M64：主控与 7014 语音模组之间是另一路 `2000000` 串口，不是控制台。
- AI-WB2：主控与 VB6824 语音模组之间的串口在模组内部，不是控制台。
- 烧录或发命令前，先关闭其他占用串口的程序；同一串口同时只能有一个进程读写。

## 2. 安装主机依赖

```sh
sudo apt update
sudo apt install -y build-essential git python3 python3-serial
sudo usermod -aG dialout "$USER"
```

`build-essential` 提供 `make`、`gcc` 和基础编译工具；`python3-serial` 提供
`pyserial`，串口工具需要。

把当前用户加入 `dialout` 组后，必须重新登录（或重启）才生效。检查：

```sh
groups | grep dialout
```

AI-M64 的构建使用 `vendor/bouffalo_sdk` 自带的 CMake，不需要单独安装。

## 3. 克隆仓库

```sh
git clone https://github.com/Ai-Thinker-AIoT/Ai-Thinker-BaiduRTC.git
cd Ai-Thinker-BaiduRTC
```

AI-M64 需要初始化共享 SDK 子模块：

```sh
git submodule update --init vendor/bouffalo_sdk
```

验证：

```sh
git submodule status
ls vendor/bouffalo_sdk/bsp/board/bl616cldk
ls vendor/bouffalo_sdk/drivers/soc/bl616cl
```

`vendor/bouffalo_sdk` 这一行开头不能是 `-`；`-` 表示子模块还没初始化。

AI-WB2 使用仓库内的 BL602 SDK（`chips/bl602/sdk`），不需要初始化
`vendor/bouffalo_sdk`。

下载中断时，删除未完成的目录后重新执行同一条命令。Git clone 不能从上次中断处续传。

## 4. 安装交叉工具链

### 4.1 AI-M64

AI-M64 使用博流公开的 GCC 14.3.0 工具链。下载预编译包并解压到
`$HOME/toolchain_gcc14`：

```sh
curl -L -o /tmp/gcc-riscv-14.3.0.tar.xz \
  https://github.com/bouffalolab/toolchain/releases/download/default/gcc-riscv-14.3.0-linux-x86_64.tar.xz
mkdir -p "$HOME/toolchain_gcc14"
tar -xJf /tmp/gcc-riscv-14.3.0.tar.xz -C "$HOME/toolchain_gcc14"
```

验证：

```sh
"$HOME/toolchain_gcc14/riscv64-unknown-elf/bin/riscv64-unknown-elf-gcc" -v
```

输出中应包含：

```text
gcc version 14.3.0
```

构建脚本会自动查找 `$HOME/toolchain_gcc14/riscv64-unknown-elf`。工具链在别的目录时：

```sh
make AXK_TOOLCHAIN_DIR="/path/to/toolchain_gcc14/riscv64-unknown-elf"
```

AI-M64 使用这套工具链，不要和系统自带的 `riscv64-unknown-elf-gcc` 或 AI-WB2
工具链混用。

### 4.2 AI-WB2

BL602 SDK 使用 SiFive GCC 10.2.0 工具链。从 SiFive 官方 Freedom Tools 下载并放到
SDK 期望的路径：

```sh
curl -L -o /tmp/sifive-toolchain.tar.gz \
  https://static.dev.sifive.com/dev-tools/freedom-tools/v2020.12/riscv64-unknown-elf-toolchain-10.2.0-2020.12.8-x86_64-linux-ubuntu14.tar.gz
mkdir -p "$HOME/toolchain_gcc_sifive_linux"
tar -xzf /tmp/sifive-toolchain.tar.gz \
  -C "$HOME/toolchain_gcc_sifive_linux" --strip-components=1
mkdir -p chips/bl602/sdk/toolchain/riscv
ln -s "$HOME/toolchain_gcc_sifive_linux" \
  chips/bl602/sdk/toolchain/riscv/Linux
```

验证：

```sh
chips/bl602/sdk/toolchain/riscv/Linux/bin/riscv64-unknown-elf-gcc -v
```

输出中应报告 GCC 10.2.0。

## 5. 编译

以下命令在仓库根目录执行。

### 5.1 AI-M64

```sh
make release
```

`release` 依次编译应用固件、联网 OTA 包和整片合并镜像。固件版本来自
`chips/bl616cl/config/axk_rtc_cfg.h`，不再接受命令行版本覆盖。

产物：

| 产物 | 路径 |
|---|---|
| 应用固件 | `chips/bl616cl/build/build/build_out/axk_bl616cl.bin` |
| 联网 OTA 包 | `chips/bl616cl/net_ota/axk_bl616cl_ota.bin` |
| 整片合并镜像 | `chips/bl616cl/build/build/build_out/whole_flash_bl616cl.bin` |

首次构建会应用 SDK 补丁。日志中 `APPLIED` 和 `SKIPPED（已应用）` 都正常；
出现补丁状态不一致时，先执行 `make clean` 再重编。

### 5.2 AI-WB2

```sh
make CHIP=bl602
```

产物：

```text
chips/bl602/build/build_out/axk.bin
```

构建会应用 `chips/bl602/patches/` 下的 BL602 SDK 补丁。

## 6. 烧录

### 6.1 AI-M64

连接控制台，让模组进入下载模式：上电瞬间把 BOOT 拉高；或在 EN 为低时拉高 BOOT，
再释放 EN。烧录完成后把 BOOT 恢复低电平并重新上电。

```sh
make flash p=/dev/ttyACM0
```

`p=` 填控制台端口。CH340 通常是 `/dev/ttyUSB0`，板载 USB 串口通常是
`/dev/ttyACM0`。烧录使用 2,000,000 波特率，控制台仍是 115,200。

这条命令会写入 boot2、`0xE000`/`0xF000` 两张分区表、应用固件和 7014 语音包，
最后回读两张分区表校验。成功时应有：

```text
PASS: 两张表的活动槽、固件槽地址/大小、镜像长度一致
```

也可以把整片镜像交给博流烧录工具写入：

```text
chips/bl616cl/build/build/build_out/whole_flash_bl616cl.bin
```

`make whole-flash` 只生成镜像，不执行 `make flash` 的 `0xF000` 分区表后处理。

### 6.2 AI-WB2

`make CHIP=bl602` 生成 `axk.bin`。烧录需要博流 BL602 烧录工具，本仓库不附带。

方式一：从博流官方下载页（`https://dev.bouffalolab.com/download`）获取
BLDevCube，选择 BL602，然后提供应用镜像，以及工具自带的 BL602 boot2、设备树和
分区文件。

方式二：把 BL602 SDK 的烧录工具放到 `chips/bl602/sdk/tools/flash_tool`，再执行：

```sh
make CHIP=bl602 flash p=/dev/ttyUSB0
```

`p=` 填 BL602 控制台端口，控制台默认 115,200。

## 7. 上电横幅

用 `115200 8N1` 打开控制台并重新上电。正常启动会打印类似横幅（MAC 和时间以实际为准）：

```text
################################################
arch:Ai-M64P-32S
board:AiPi-PalChatV3-BD,Open
company:Ai-Thinker|B&T
ble_mac:001122334456
wifi_mac:001122334455
sdk_version:v2.3.40
firmware_version:1.2
compile_time:Dec  9 2026 17:53:14
ready
################################################
{"role":"AI board","msgType":"status","data":"AI Start"}
```

字段含义：

| 字段 | 含义 |
|---|---|
| `arch` | 模组型号。AI-M64P 为 `Ai-M64P-32S`；AI-WB2 为 `Ai-WV01-32S` |
| `board` | 板名和参数状态。`Auth` 表示百度 RTC 四项参数齐全；`Open` 表示至少缺一项 |
| `ble_mac` / `wifi_mac` | 设备 MAC。配网名称取 `wifi_mac` 末两字节 |
| `sdk_version` | 博流 SDK 版本 |
| `firmware_version` | 固件版本，来自板级产品配置头 |
| `compile_time` | 编译时间 |
| `ready` | 横幅结束 |
| `AI Start` | 启动后的第一条状态消息，不属于横幅 |

刚烧录、还没写百度 RTC 参数时，`board` 行是 `Open`；写入参数并重启后变成 `Auth`。

## 8. 写入百度 RTC 参数

设备需要四项参数才能连上百度 RTC：

| 参数 | 长度 | 说明 |
|---|---:|---|
| `app_id` | 15 | 百度 RTC 应用 ID |
| `license_key` | 32 | 百度 RTC License |
| `ak` | 26 | Access Key |
| `sk` | 32 | Secret Key |

不要把真实参数写进仓库、文档、日志或提交。参数保存在设备 NVS；重新烧录应用通常保留，
整片擦除会清空。

在 `115200 8N1` 控制台逐条发送，命令不带 `AT+` 前缀，每条以 CRLF 结尾：

```text
brtc-appid-set <APP_ID>
brtc-license-set <LICENSE_KEY>
brtc-aksk-set <AK> <SK>
```

把尖括号里的值换成实际参数；值里不能有空格。

正常返回：

```json
{"role":"AI board","msgType":"status","data":"BRTC_APPID_SET"}
{"role":"AI board","msgType":"status","data":"BRTC_LICENSE_SET"}
{"role":"AI board","msgType":"status","data":"BRTC_AKSK_SET"}
```

长度不对时返回：

```json
{"role":"AI board","msgType":"status","data":"ERROR:APPID_LEN_INVALID(EXPECT_15)"}
```

三条命令都写完后重启。横幅应从 `Open` 变成 `Auth`。`Auth` 只说明四项参数齐全且
长度正确；参数是否有效，要等出现 `BRTC_READY` 才能确认。

常用控制台命令：

```text
brtc-config-get        # 查看当前四项参数（按机密信息处理）
volume-set 60          # 设置音量，范围 0~100
volume-check           # 查询当前音量
```

## 9. Wi-Fi 配网

配网只配置 Wi-Fi，不写入百度 RTC 参数。

### 9.1 AI-M64：网页配网

1. 说唤醒词 `你好小安`，听到提示后说 `开始配网`。
2. 设备启动开放热点 `AiPi-PalChatV3-XXXX`，`XXXX` 是 `wifi_mac` 末两字节的大写
   十六进制。
3. 手机连接该热点。提示“无互联网连接”时，选择继续使用。
4. 配网页没有自动弹出时，用手机浏览器打开 `http://192.168.169.1/`。
5. 选择 2.4 GHz 网络，输入密码并提交。
6. 成功后页面提示已连接，热点关闭，设备连接到目标网络。

配网页 120 秒无操作会关闭热点；需要重新配网时再说一次 `开始配网`。

### 9.2 AI-WB2：BLE 配网

1. 说唤醒词 `你好小安`，听到提示后说 `开始配网`。
2. 在手机上打开支持 BLUFI 的配网应用。
3. 选择名称以 `BL602_BD` 开头的设备（完整名称包含 MAC 地址）。
4. 选择 2.4 GHz 网络，输入密码并发送。

AI-WB2 固件提供标准 BLUFI GATT 服务（`0xFFFF`/`FF01`/`FF02`）。

### 9.3 设备侧预期日志

配网成功后，串口依次出现：

```json
{"role":"AI board","msgType":"status","data":"1.WiFi connect OK"}
{"role":"AI board","msgType":"status","data":"BRTC_CONNECTING"}
{"role":"AI board","msgType":"status","data":"BRTC_READY"}
```

`BRTC_READY` 表示可以对话。如果一直停在 `BRTC_CONNECTING`，先检查横幅是不是
`Auth`；`Open` 说明百度 RTC 参数还没写全。

## 10. 验证对话

出现 `BRTC_READY` 后：

1. 说 `你好小安`，设备播放唤醒提示。
2. 说一句测试语，例如 `今天天气怎么样` 或 `介绍一下你自己`。
3. 等待设备回答。

控制台会打印唤醒和对话状态行；回答内容由云端生成，文字不固定。

注意：

- 唤醒后 20 秒内不说话，会话自动退出；重新说唤醒词即可。
- 默认日志级别不输出底层调试细节。

## 11. 常见问题

| 现象 | 处理 |
|---|---|
| 克隆、子模块或工具链下载失败 | 等待并重试；删除未完成目录；检查网络和代理 |
| `riscv64-unknown-elf-gcc: command not found` | 工具链没装或路径不对。AI-M64 检查 `$HOME/toolchain_gcc14/riscv64-unknown-elf/bin`；AI-WB2 检查 `chips/bl602/sdk/toolchain/riscv/Linux/bin` |
| AI-M64 构建提示工具链版本不匹配 | 使用本文 GitHub Release 地址的 GCC 14.3.0 工具链 |
| `vendor/bouffalo_sdk` 为空或缺少 `bl616cl` | 执行 `git submodule update --init vendor/bouffalo_sdk`；检查 GitHub 访问 |
| 补丁状态不一致 | 执行 `git submodule update --force vendor/bouffalo_sdk`，再 `make clean` 后重编 |
| 打不开串口（`Permission denied`） | 把用户加入 `dialout` 并重新登录；检查 `/dev/ttyUSB0`、`/dev/ttyACM0` 权限 |
| 烧录工具一直等待设备 | 确认上电瞬间 BOOT 为高、EN 为高、端口正确且没有被其他程序占用 |
| 参数命令返回 `*_LEN_INVALID` | 参数长度不是 15/32/26/32，或值里带了空格 |
| 配网页打不开 | 确认手机连着设备热点；使用 `http://192.168.169.1/`，不要用 HTTPS |
| 配网超时 | 页面 120 秒无操作会关闭热点；重新说 `开始配网` |
| 一直没有 `BRTC_READY` | 先看横幅是 `Auth` 还是 `Open`，再检查 Wi-Fi 连接和参数有效性 |
| 唤醒后没反应 | 确认已出现 `BRTC_READY`；唤醒后 20 秒内说话，再说一次唤醒词 |
