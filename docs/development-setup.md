# Development setup: from clone to conversation

This guide builds and runs the firmware on Ai-Thinker AI-M64 and AI-WB2 module
families. It covers host setup, toolchains, build, flashing, Baidu RTC
credentials, provisioning and a first voice conversation.

Completion check: the console prints `BRTC_READY`, and the device answers after
the wake word.

> Commands below are ready to copy after the prerequisites are installed.
> Values in `<...>` must be replaced with your own. Adjust serial ports and
> toolchain paths to match your host.

## 1. Prepare

### 1.1 Host

- Ubuntu 22.04 or 24.04, physical machine or virtual machine.
- At least 30 GB of free disk. The repository, `chips/bl602/sdk`,
  `vendor/bouffalo_sdk` and build outputs need space.
- Network access to GitHub and SiFive's download site.
- A user in the `sudo` group.

### 1.2 Hardware and accounts

- One AI-M64 board (for example Ai-M64P-32S) or one AI-WB2 board
  (for example AI-WV01-32S).
- One USB data cable that provides both serial console and power.
- A 2.4 GHz Wi-Fi router and a phone for provisioning.
- Baidu RTC credentials: `app_id`, `license_key`, `ak` and `sk`.
  Without them, building, flashing and Wi-Fi provisioning still work, but the
  device cannot connect to Baidu RTC or hold a conversation.

### 1.3 Serial ports

- Console: `115200 8N1`. Use it for boot logs and text commands.
- AI-M64: the link between the main controller and the 7014 voice module is a
  separate `2000000` port. It is not the console.
- AI-WB2: the link between the main controller and the VB6824 voice module is
  internal. It is not the console.
- Close other programs that hold the port before flashing or sending commands.
  Only one process may read or write a serial port at a time.

## 2. Install host dependencies

```sh
sudo apt update
sudo apt install -y build-essential git python3 python3-serial
sudo usermod -aG dialout "$USER"
```

`build-essential` provides `make`, `gcc` and basic build tools. `python3-serial`
provides `pyserial` for the serial tools.

Log out and back in after adding the `dialout` group, then check:

```sh
groups | grep dialout
```

`cmake` does not need a separate install; the build uses the copy shipped with
`vendor/bouffalo_sdk` for AI-M64.

## 3. Clone the repository

```sh
git clone https://github.com/Ai-Thinker-AIoT/Ai-Thinker-BaiduRTC.git
cd Ai-Thinker-BaiduRTC
```

For AI-M64, initialize the shared SDK submodule:

```sh
git submodule update --init vendor/bouffalo_sdk
```

Verify:

```sh
git submodule status
ls vendor/bouffalo_sdk/bsp/board/bl616cldk
ls vendor/bouffalo_sdk/drivers/soc/bl616cl
```

The `vendor/bouffalo_sdk` line must not start with `-`. A leading `-` means the
submodule is not initialized.

AI-WB2 uses the in-tree BL602 SDK under `chips/bl602/sdk`; it does not need the
`vendor/bouffalo_sdk` submodule.

If a download is interrupted, delete the incomplete directory and run the same
command again. Git clone cannot resume from a partial transfer.

## 4. Install a cross toolchain

### 4.1 AI-M64

The AI-M64 build uses Bouffalo's GCC 14.3.0 toolchain. Download the public
prebuilt release and extract it under `$HOME/toolchain_gcc14`:

```sh
curl -L -o /tmp/gcc-riscv-14.3.0.tar.xz \
  https://github.com/bouffalolab/toolchain/releases/download/default/gcc-riscv-14.3.0-linux-x86_64.tar.xz
mkdir -p "$HOME/toolchain_gcc14"
tar -xJf /tmp/gcc-riscv-14.3.0.tar.xz -C "$HOME/toolchain_gcc14"
```

Verify:

```sh
"$HOME/toolchain_gcc14/riscv64-unknown-elf/bin/riscv64-unknown-elf-gcc" -v
```

The output should contain:

```text
gcc version 14.3.0
```

The build looks for `$HOME/toolchain_gcc14/riscv64-unknown-elf` automatically.
To use a different location:

```sh
make AXK_TOOLCHAIN_DIR="/path/to/toolchain_gcc14/riscv64-unknown-elf"
```

Use this toolchain release for AI-M64; do not mix it with the host
`riscv64-unknown-elf-gcc` or the AI-WB2 toolchain.

### 4.2 AI-WB2

The BL602 SDK uses the SiFive GCC 10.2.0 toolchain. Download the official
SiFive Freedom Tools release and expose it at the path expected by the SDK:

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

Verify:

```sh
chips/bl602/sdk/toolchain/riscv/Linux/bin/riscv64-unknown-elf-gcc -v
```

The output should report GCC 10.2.0.

## 5. Build

Run commands from the repository root.

### 5.1 AI-M64

```sh
make release
```

`release` builds the application, the network OTA package and the whole-flash
image. The firmware version comes from `chips/bl616cl/config/axk_rtc_cfg.h`;
there is no command-line version override.

Expected outputs:

| Output | Path |
|---|---|
| Application | `chips/bl616cl/build/build/build_out/axk_bl616cl.bin` |
| Network OTA | `chips/bl616cl/net_ota/axk_bl616cl_ota.bin` |
| Whole-flash image | `chips/bl616cl/build/build/build_out/whole_flash_bl616cl.bin` |

The build applies SDK patches on the first run. Messages containing `APPLIED`
or `SKIPPED (already applied)` are both normal. If the build reports a patch
state mismatch, run `make clean` and build again.

### 5.2 AI-WB2

```sh
make CHIP=bl602
```

Output:

```text
chips/bl602/build/build_out/axk.bin
```

The build also applies the BL602 SDK patches under `chips/bl602/patches/`.

## 6. Flash

### 6.1 AI-M64

Connect the console to the board, then put the module into download mode:
hold BOOT high at power-up, or pull BOOT high while EN is low and release EN.
After flashing, return BOOT low and power-cycle.

```sh
make flash p=/dev/ttyACM0
```

Use the port that belongs to the console. A CH340 adapter is usually
`/dev/ttyUSB0`; an on-board USB serial port is usually `/dev/ttyACM0`. The
flasher uses 2,000,000 baud; the console remains 115,200.

The command writes boot2, the `0xE000`/`0xF000` partition tables, the
application and the 7014 voice package, then reads both partition tables back.
A successful run ends with a message like:

```text
PASS: 两张表的活动槽、固件槽地址/大小、镜像长度一致
```

The whole-flash image can also be written with Bouffalo's flashing tool:

```text
chips/bl616cl/build/build/build_out/whole_flash_bl616cl.bin
```

`make whole-flash` only creates the image. It does not run the `0xF000`
partition-table post-processing used by `make flash`.

### 6.2 AI-WB2

`make CHIP=bl602` produces `axk.bin`. Flashing needs Bouffalo's BL602 flash
tool, which is not bundled in this repository.

Option A: use BLDevCube from the official Bouffalo download page
(`https://dev.bouffalolab.com/download`). Select BL602, then provide the
application image and the BL602 boot2, device-tree and partition files shipped
with the tool.

Option B: place the BL602 SDK flash tool under
`chips/bl602/sdk/tools/flash_tool`, then run:

```sh
make CHIP=bl602 flash p=/dev/ttyUSB0
```

The port is the BL602 console port. The default console speed is 115,200.

## 7. Power-on banner

Open the console at `115200 8N1` and power-cycle the board. A normal boot prints
a banner like this (MAC addresses and timestamps vary):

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

Field meanings:

| Field | Meaning |
|---|---|
| `arch` | Module model. AI-M64P reports `Ai-M64P-32S`; AI-WB2 reports `Ai-WV01-32S` |
| `board` | Board name and credential state. `Auth` means all four Baidu RTC values are present; `Open` means at least one is missing |
| `ble_mac` / `wifi_mac` | Device MAC addresses. The provisioning name uses the last two bytes of `wifi_mac` |
| `sdk_version` | Vendor SDK version |
| `firmware_version` | Firmware version from the board configuration header |
| `compile_time` | Build timestamp |
| `ready` | End of the banner |
| `AI Start` | First status message after boot; not part of the banner |

A freshly flashed device without Baidu RTC credentials shows `Open`. After the
credentials are written and the device reboots, the same line shows `Auth`.

## 8. Write Baidu RTC credentials

The device needs four values before it can connect to Baidu RTC:

| Value | Length | Meaning |
|---|---:|---|
| `app_id` | 15 | Baidu RTC application ID |
| `license_key` | 32 | Baidu RTC license |
| `ak` | 26 | Access key |
| `sk` | 32 | Secret key |

Do not commit real values to the repository, documentation, logs or issue
tracker. The values are stored in device NVS. Reflashing the application
normally preserves them; a full chip erase clears them.

Send the commands on the `115200 8N1` console. Commands have no `AT+` prefix
and end with CRLF:

```text
brtc-appid-set <APP_ID>
brtc-license-set <LICENSE_KEY>
brtc-aksk-set <AK> <SK>
```

Replace the placeholders with real values. Values must not contain spaces.

Expected replies:

```json
{"role":"AI board","msgType":"status","data":"BRTC_APPID_SET"}
{"role":"AI board","msgType":"status","data":"BRTC_LICENSE_SET"}
{"role":"AI board","msgType":"status","data":"BRTC_AKSK_SET"}
```

A length mismatch returns an error such as:

```json
{"role":"AI board","msgType":"status","data":"ERROR:APPID_LEN_INVALID(EXPECT_15)"}
```

Reboot after all three commands. The banner should change from `Open` to `Auth`.
`Auth` only means the four values are present and have the right shape. Whether
they are valid is confirmed when `BRTC_READY` appears.

Useful console commands:

```text
brtc-config-get        # show the current four values (handle as secrets)
volume-set 60          # set volume, 0-100
volume-check           # read the current volume
```

## 9. Provision Wi-Fi

Provisioning only configures Wi-Fi. It does not write the Baidu RTC values.

### 9.1 AI-M64: web provisioning

1. Say the wake word `你好小安` (nǐ hǎo xiǎo ān), then say `开始配网`.
2. The device starts an open hotspot named `AiPi-PalChatV3-XXXX`, where `XXXX`
   is the last two bytes of `wifi_mac` in uppercase hex.
3. Connect the phone to that hotspot. If the phone warns that the network has no
   internet access, choose to stay connected.
4. Open `http://192.168.169.1/` if the page does not open automatically.
5. Select a 2.4 GHz network, enter the password and submit.
6. On success the page reports the connection, the hotspot closes, and the
   device reconnects to the selected network.

The provisioning page times out after 120 seconds without interaction. Enter
provisioning again if it closes.

### 9.2 AI-WB2: BLE provisioning

1. Say the wake word `你好小安`, then say `开始配网`.
2. Open a BLUFI-compatible provisioning app on the phone.
3. Select the device whose name starts with `BL602_BD` (the full name includes
   the MAC address).
4. Choose the 2.4 GHz network, enter the password and send it.

The AI-WB2 firmware exposes the standard BLUFI GATT service
(`0xFFFF`/`FF01`/`FF02`).

### 9.3 Expected device log

After successful provisioning, the console prints:

```json
{"role":"AI board","msgType":"status","data":"1.WiFi connect OK"}
{"role":"AI board","msgType":"status","data":"BRTC_CONNECTING"}
{"role":"AI board","msgType":"status","data":"BRTC_READY"}
```

`BRTC_READY` means the device is ready for a conversation. If it stays at
`BRTC_CONNECTING`, check that the banner says `Auth`; `Open` means the Baidu RTC
values are incomplete.

## 10. Verify a conversation

After `BRTC_READY`:

1. Say `你好小安`. The device plays a wake prompt.
2. Say a test sentence, for example `今天天气怎么样` or `介绍一下你自己`.
3. Wait for the answer.

The console prints wake and dialog status lines. The spoken answer comes from
the cloud and is not fixed text.

Notes:

- The session exits after 20 seconds without speech. Say the wake word again.
- The default log level does not print low-level debug details.

## 11. Troubleshooting

| Symptom | Action |
|---|---|
| Clone, submodule or toolchain download fails | Wait and retry; delete incomplete directories; check network and proxy settings |
| `riscv64-unknown-elf-gcc: command not found` | Toolchain missing or path wrong. Check `$HOME/toolchain_gcc14/riscv64-unknown-elf/bin` for AI-M64, or `chips/bl602/sdk/toolchain/riscv/Linux/bin` for AI-WB2 |
| AI-M64 build reports a toolchain version mismatch | Use the GCC 14.3.0 toolchain from the GitHub release above |
| `vendor/bouffalo_sdk` is empty or lacks `bl616cl` | Run `git submodule update --init vendor/bouffalo_sdk`; check GitHub access |
| Patch state mismatch | Restore the SDK baseline with `git submodule update --force vendor/bouffalo_sdk`, then `make clean` and rebuild |
| Serial port permission denied | Add the user to `dialout`, log out and back in; check `ls -l /dev/ttyUSB0 /dev/ttyACM0` |
| Flasher waits for the device | Check BOOT is high at power-up, EN is high, the port is correct and no other program holds it |
| Credential command returns `*_LEN_INVALID` | The value length is not 15/32/26/32, or the value contains a space |
| Provisioning page does not open | Confirm the phone is on the device hotspot; use `http://192.168.169.1/`, not HTTPS |
| Provisioning times out | The page closes after 120 seconds; say `开始配网` again |
| No `BRTC_READY` | Check the banner for `Auth` vs `Open`, then check Wi-Fi association and credential validity |
| No response after the wake word | Confirm `BRTC_READY`; speak within 20 seconds and repeat the wake word |
