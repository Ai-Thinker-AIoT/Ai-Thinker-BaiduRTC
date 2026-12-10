#!/usr/bin/env python3
"""串口 AT 指令批量执行与抓取工具

按顺序下发一条或多条控制台命令，并把串口输出带时间戳落盘，供验收与回归使用。

用法：
  tools/at_test.py --port /dev/ttyACM0 --out /tmp/at.log \
      --cmd "system-info" --cmd "wifi-status" --interval 1.5
  tools/at_test.py --port /dev/ttyACM0 --out /tmp/boot.log \
      --rts-reset --pre-delay 12 --cmd "system-info"

选项：
  --cmd        要下发的命令，可重复；命令之间按 --interval 间隔发送
  --interval   命令间隔秒数，默认 1.5
  --pre-delay  打开串口（或复位）后先抓取的秒数，默认 1.0
  --post-delay 最后一条命令后继续抓取的秒数，默认 2.0
  --rts-reset  抓取前用 RTS 脉冲复位模组（本板 RTS 反相：高=复位）
  --wait-for   发送命令前等待出现的文本（如 BRTC_READY），避免与上电初始化
               及开机提示音重叠；默认不等待
  --wait-timeout 等待该文本的最长秒数，默认 60
  --settle     等到文本后再静默等待的秒数，默认 2

说明：本板打开串口时必须显式 setDTR(True)、setRTS(False)，否则模组会被
外部复位信号按住。
"""

import argparse
import sys
import time
from datetime import datetime

import serial


def stamp() -> str:
    now = datetime.now()
    return now.strftime("[%H:%M:%S.") + f"{now.microsecond // 1000:03d}] "


def main() -> int:
    ap = argparse.ArgumentParser(description="串口 AT 指令批量执行与抓取")
    ap.add_argument("--port", default="/dev/ttyACM0")
    ap.add_argument("--baud", type=int, default=115200)
    ap.add_argument("--out", required=True)
    ap.add_argument("--cmd", action="append", default=[])
    ap.add_argument("--interval", type=float, default=1.5)
    ap.add_argument("--pre-delay", type=float, default=1.0)
    ap.add_argument("--post-delay", type=float, default=2.0)
    ap.add_argument("--rts-reset", action="store_true")
    ap.add_argument("--wait-for", default=None)
    ap.add_argument("--wait-timeout", type=float, default=60.0)
    ap.add_argument("--settle", type=float, default=2.0)
    args = ap.parse_args()

    try:
        ser = serial.Serial(args.port, args.baud, timeout=0.1)
    except serial.SerialException as exc:
        print(f"[at_test] 打开 {args.port} 失败: {exc}", file=sys.stderr)
        return 2

    log = open(args.out, "w", encoding="utf-8")

    def pump(seconds: float) -> None:
        deadline = time.time() + seconds
        buf = b""
        while time.time() < deadline:
            chunk = ser.read(256)
            if not chunk:
                continue
            buf += chunk
            while b"\n" in buf:
                line, buf = buf.split(b"\n", 1)
                text = line.decode("utf-8", "replace").rstrip("\r")
                if text:
                    out = stamp() + text
                    print(out, flush=True)
                    log.write(out + "\n")
                    log.flush()
        if buf:
            text = buf.decode("utf-8", "replace").rstrip("\r")
            if text:
                out = stamp() + text
                print(out, flush=True)
                log.write(out + "\n")
                log.flush()

    def wait_for(text: str, timeout: float) -> bool:
        """等待串口出现指定文本，返回是否在超时前出现。"""
        deadline = time.time() + timeout
        buf = b""
        while time.time() < deadline:
            chunk = ser.read(256)
            if not chunk:
                continue
            buf += chunk
            while b"\n" in buf:
                line, buf = buf.split(b"\n", 1)
                content = line.decode("utf-8", "replace").rstrip("\r")
                if content:
                    out = stamp() + content
                    print(out, flush=True)
                    log.write(out + "\n")
                    log.flush()
                if text in content:
                    return True
        return False

    with ser:
        ser.setDTR(True)   # 运行模式
        ser.setRTS(False)  # 释放复位
        time.sleep(0.05)
        if args.rts_reset:
            print("[at_test] RTS 复位脉冲", flush=True)
            ser.setRTS(True)
            time.sleep(0.2)
            ser.setRTS(False)
        pump(args.pre_delay)

        if args.wait_for:
            print(f"[at_test] 等待 {args.wait_for} ...", flush=True)
            if wait_for(args.wait_for, args.wait_timeout):
                print(f"[at_test] 已就绪，静默等待 {args.settle}s", flush=True)
            else:
                print(f"[at_test] 等待 {args.wait_for} 超时，继续执行", flush=True)
            pump(args.settle)

        for cmd in args.cmd:
            mark = f"===== SEND: {cmd} ====="
            print(stamp() + mark, flush=True)
            log.write(stamp() + mark + "\n")
            log.flush()
            ser.write((cmd + "\r\n").encode())
            pump(args.interval)

        if args.post_delay > 0:
            pump(args.post_delay)

    log.close()
    print(f"[at_test] 输出已写入 {args.out}", flush=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
