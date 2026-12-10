#!/usr/bin/env python3
"""UART-MCP 常驻应答器：模拟 MCU 的 mcp-responsive 应答，供真实语音联调。

用法：
  tools/mcp_mcu_daemon.py --port /dev/ttyACM0
  tools/mcp_mcu_daemon.py --port /dev/ttyACM0 --delay-ms 300 --log /tmp/mcu_daemon.log
  tools/mcp_mcu_daemon.py --port /dev/ttyACM0 --fail-every 5      # 验证失败词条
  tools/mcp_mcu_daemon.py --port /dev/ttyACM0 --timeout-every 3   # 验证 5 秒超时

行为：
- 只做应答：收到 AI 板的 `mcp_set` 即回 `mcp-responsive true`（可注入 false/不应答）；
- 不发送 `mcp-tool` 注册：百度 RTC 方案不依赖工具注册；`--mode 1` 只切执行
  路径（不注册工具），用于设备复位后仍能验证应答闭环；
- 逐条校验 tool/cmd 与 cmd_id 是否和 41 条词表一致，不一致回 false 并记录；
- 应答结果写日志文件，便于事后与 616CL 侧 `[VOICE-CMD] mcp done` 对照。

注意：串口同一时刻只能有一个持有者。运行前关闭 MCP 串口分栏与抓取进程，
停止本脚本后再做烧录或抓日志。
"""

import argparse
import os
import re
import sys
import threading
import time

import serial

# 41 条词表中 2-40 的映射：tool -> cmd -> 命令 ID（与 616CL 词表一致）
CMD_TABLE = {
    "light": {"on": 2, "off": 3},
    "air_conditioner": {"on": 4, "off": 5, "temp_up": 6, "temp_down": 7,
                        "cool": 8, "heat": 9},
    "fan": {"on": 10, "off": 11, "oscillate_on": 12, "oscillate_off": 13,
            "speed_up": 14, "speed_down": 15},
    "curtain": {"open": 16, "close": 17},
    "door_lock": {"open": 18, "close": 19},
    "tv": {"on": 20, "off": 21},
    "robot_vacuum": {"start": 22, "stop": 23},
    "socket": {"on": 24, "off": 25},
    "music": {"play": 26, "pause": 27, "next": 28, "prev": 29},
    "mode": {"bluetooth": 30, "dialog": 31},
    "volume": {"volume_up": 32, "volume_down": 33},
    "toilet": {"seat_open": 34, "seat_close": 35, "flush": 36,
               "hip_wash": 37, "female_wash": 38, "dry": 39,
               "stop_wash": 40},
}

# AI 板输出的 mcp_set 行；只抓这一行的 JSON 主体（行内可能混有其它日志）
MCP_SET_RE = re.compile(r'\{"role":"AI board","msgType":"mcp_set","tools":"([^"]+)",'
                        r'"data":\{"cmd":"([^"]+)","cmd_id":(\d+)\}\}')


class Daemon:
    def __init__(self, ser, args):
        self.ser = ser
        self.args = args
        self.seq = 0
        self.ok_count = 0
        self.fail_count = 0
        self.timeout_count = 0
        self.invalid_count = 0
        self.log_file = open(args.log, "a", encoding="utf-8") if args.log else None

    def close(self):
        if self.log_file:
            self.log_file.close()

    def log(self, text):
        line = "[%s] %s" % (time.strftime("%H:%M:%S"), text)
        print(line, flush=True)
        if self.log_file:
            self.log_file.write(line + "\n")
            self.log_file.flush()

    def send_line(self, line):
        self.ser.write((line + "\r\n").encode("utf-8"))
        self.ser.flush()

    def respond(self, ok, desc):
        value = "true" if ok else "false"
        if self.args.delay_ms > 0:
            time.sleep(self.args.delay_ms / 1000.0)
        self.send_line('mcp-responsive {"role":"MCU","msgType":"status",'
                       '"data":"%s"}' % value)
        if ok:
            self.ok_count += 1
        else:
            self.fail_count += 1
        self.log("#%d 应答 %s（%s）" % (self.seq, value, desc))

    def handle_line(self, line):
        """处理一行串口输出；无 mcp_set 时直接返回。"""
        if self.args.verbose and any(k in line for k in (
                "BRTC_READY", "VOICE-CMD", "mcp-mode", "play sys voic index: 3",
                "play sys voic index: 46", "[TEST]")):
            self.log("RX " + line.strip()[:200])
        match = MCP_SET_RE.search(line)
        if match is None:
            return
        tool, cmd, cmd_id = match.group(1), match.group(2), int(match.group(3))
        self.seq += 1
        desc = "tool=%s cmd=%s cmd_id=%s" % (tool, cmd, cmd_id)

        expected = CMD_TABLE.get(tool, {}).get(cmd)
        if expected is None:
            self.invalid_count += 1
            self.log("#%d 未知 tool/cmd：%s" % (self.seq, desc))
            self.respond(False, desc)
            return
        if cmd_id != expected:
            self.invalid_count += 1
            self.log("#%d cmd_id 不匹配（期望 %d）：%s" % (self.seq, expected, desc))
            self.respond(False, desc)
            return

        self.log("#%d %s" % (self.seq, desc))
        if self.args.timeout_every and self.seq % self.args.timeout_every == 0:
            self.timeout_count += 1
            self.log("#%d 注入超时：不应答" % self.seq)
            return
        if self.args.fail_every and self.seq % self.args.fail_every == 0:
            self.respond(False, desc)
            return
        self.respond(True, desc)

    def summary(self):
        self.log("汇总：命令 %d 条，true %d，false %d，超时 %d，异常 %d"
                 % (self.seq, self.ok_count, self.fail_count,
                    self.timeout_count, self.invalid_count))


def main():
    ap = argparse.ArgumentParser(description="UART-MCP 常驻应答器（只回 mcp-responsive）")
    ap.add_argument("--port",
                    default=os.environ.get("AXK_SERIAL_PORT", "/dev/ttyACM0"),
                    help="串口设备，默认 $AXK_SERIAL_PORT 或 /dev/ttyACM0")
    ap.add_argument("--baud", type=int, default=115200)
    ap.add_argument("--delay-ms", type=int, default=0,
                    help="收到命令后延迟多少毫秒再应答")
    ap.add_argument("--fail-every", type=int, default=0, metavar="N",
                    help="每 N 条命令回一次 false")
    ap.add_argument("--timeout-every", type=int, default=0, metavar="N",
                    help="每 N 条命令不应答（5 秒超时路径）")
    ap.add_argument("--count", type=int, default=0,
                    help="应答 N 条后退出；0=直到 Ctrl-C")
    ap.add_argument("--mode", choices=("0", "1"), default=None,
                    help="启动时发送 mcp-mode N（不注册工具）；设备复位后建议 1")
    ap.add_argument("--start-cmd", default=None,
                    help="切模式后发送的一条测试命令，如 voice-inject-all")
    ap.add_argument("--inject-ids", default=None,
                    help="按逗号分隔的命令 ID 逐个注入，如 2,3,4,30,31,34")
    ap.add_argument("--inject-gap", type=float, default=3.0,
                    help="两次注入之间的秒数（音乐类建议 15）")
    ap.add_argument("--duration", type=float, default=0.0,
                    help="运行秒数；0=直到 Ctrl-C 或 --count")
    ap.add_argument("--verbose", action="store_true",
                    help="额外打印 BRTC_READY/VOICE-CMD/mcp-mode 等状态行")
    ap.add_argument("--log", default=None, help="日志文件（追加写）")
    args = ap.parse_args()

    try:
        ser = serial.Serial(args.port, args.baud, timeout=0.1)
    except serial.SerialException as exc:
        print("[mcu] 打开 %s 失败：%s（先关闭 MCP 串口分栏或其它抓取进程）"
              % (args.port, exc), file=sys.stderr)
        return 2

    # 本板 DTR 高=运行、RTS 低=释放复位；RTS 置位会读不到字节。
    ser.setDTR(True)
    ser.setRTS(False)
    time.sleep(0.05)
    ser.reset_input_buffer()

    mcu = Daemon(ser, args)
    mcu.log("常驻应答已启动：%s（不注册工具，只回 mcp-responsive）" % args.port)
    if args.mode is not None:
        mcu.log("发送 mcp-mode %s" % args.mode)
        mcu.send_line("mcp-mode " + args.mode)
        time.sleep(0.2)
    if args.start_cmd:
        mcu.log("发送测试命令 %s" % args.start_cmd)
        mcu.send_line(args.start_cmd)
        time.sleep(0.2)
    if args.inject_ids:
        ids = [int(x) for x in args.inject_ids.split(",") if x.strip()]

        def inject_worker():
            time.sleep(1.5)
            for cmd_id in ids:
                mcu.log("注入 voice-inject %d" % cmd_id)
                mcu.send_line("voice-inject %d" % cmd_id)
                time.sleep(args.inject_gap)

        threading.Thread(target=inject_worker, daemon=True).start()
    started = time.time()
    buf = b""
    try:
        while True:
            if args.duration and time.time() - started >= args.duration:
                break
            data = ser.read(4096)
            if not data:
                time.sleep(0.01)
                continue
            buf += data
            while b"\n" in buf:
                raw, buf = buf.split(b"\n", 1)
                mcu.handle_line(raw.decode("utf-8", errors="replace"))
            if args.count and mcu.seq >= args.count:
                break
    except KeyboardInterrupt:
        pass
    finally:
        mcu.summary()
        mcu.close()
        ser.close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
