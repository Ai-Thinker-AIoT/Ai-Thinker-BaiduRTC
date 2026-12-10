#!/usr/bin/env python3
"""串口抓取 + DTR/RTS 硬件复位（全闭环调试工具）

用法：
  tools/serial_capture.py --port /dev/ttyACM0 --out /tmp/boot.log --duration 60
  tools/serial_capture.py --port /dev/ttyACM0 --rts-reset --out /tmp/reboot.log
  tools/serial_capture.py --port /dev/ttyACM0 --rts-reset --duration 90 --out /tmp/idle.log

选项：
  --rts-reset   抓取前 RTS 脉冲复位模组（本板 RTS 反相：高=复位，低=运行）
  --dtr-reset   抓取前 DTR 脉冲复位（按板接线选择）
  --duration N  抓取 N 秒后自动退出；0 = 直到 Ctrl-C
"""

import argparse
import serial
import sys
import time


def main():
    ap = argparse.ArgumentParser(description="串口抓取 + 硬件复位")
    ap.add_argument("--port", required=True, help="串口设备，如 /dev/ttyACM0")
    ap.add_argument("--baud", type=int, default=115200)
    ap.add_argument("--out", required=True, help="输出日志文件")
    ap.add_argument("--duration", type=float, default=0.0,
                    help="抓取秒数；0=直到 Ctrl-C")
    ap.add_argument("--rts-reset", action="store_true",
                    help="抓取前 RTS 脉冲复位模组")
    ap.add_argument("--dtr-reset", action="store_true",
                    help="抓取前 DTR 脉冲复位模组")
    ap.add_argument("--skip-coredump", action="store_true",
                    help="看到 BFLB COREDUMP 后自动发 $ 跳过慢速 UART 转储，让片上 backtrace 打印")
    args = ap.parse_args()

    try:
        ser = serial.Serial(args.port, args.baud, timeout=0.2)
    except serial.SerialException as e:
        print(f"[capture] 打开 {args.port} 失败: {e}", file=sys.stderr)
        return 2

    with ser:
        # 本板 RTS 反相（高=复位，低=运行）；pyserial 打开端口时可能
        # 默认置位 RTS，非复位场景必须显式释放到运行态，否则模组会被
        # 外部复位信号一直按住。
        ser.setDTR(True)      # 运行模式（GPIO8 拉高）
        ser.setRTS(False)     # 释放复位
        time.sleep(0.05)
        if args.rts_reset:
            print("[capture] RTS 复位脉冲...", flush=True)
            ser.setDTR(True)      # 运行模式（GPIO8 拉高）
            time.sleep(0.05)
            ser.setRTS(True)      # 复位拉高（反相）
            time.sleep(0.2)
            ser.setRTS(False)     # 释放复位，模组启动
            time.sleep(0.05)
        if args.dtr_reset:
            print("[capture] DTR 复位脉冲...", flush=True)
            ser.setDTR(False)
            time.sleep(0.1)
            ser.setDTR(True)
            time.sleep(0.05)
        ser.reset_input_buffer()

        start = time.time()
        tail = b""
        skipped = False
        with open(args.out, "wb") as f:
            print(f"[capture] {args.port} @ {args.baud} -> {args.out}",
                  flush=True)
            while True:
                data = ser.read(4096)
                if data:
                    if args.skip_coredump and not skipped:
                        scan = tail + data
                        if b"BFLB COREDUMP" in scan:
                            # coredump.c 每 1 KB 检查一次 UART；$ 让它跳过慢速
                            # UART 转储，随后 backtrace_tasks_all_isr 打印任务栈。
                            ser.write(b"$")
                            skipped = True
                            print("[capture] 发送 $ 跳过 coredump", flush=True)
                        tail = scan[-32:]
                    ts = time.time() - start
                    f.write(f"[+{ts:9.3f}] ".encode("ascii"))
                    f.write(data)
                    f.flush()
                if args.duration > 0 and (time.time() - start) >= args.duration:
                    break
    print(f"[capture] 完成，日志: {args.out}", flush=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
