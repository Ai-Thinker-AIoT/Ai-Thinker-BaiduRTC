#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
@file      flash_616cl_post.py
@brief     BL616CL 整片烧录后回读双分区表并校验
@author    Master-Yang
@date      2026-12-02
@version   1.1.0

主烧录配置同时写 0xE000 与 0xF000 两张分区表；本脚本一次回读
0xE000~0xF133，按固定偏移拆成两张表，再调用 check_ptable.py 校验。
不再单独发起 0xF000 写会话，避免主烧录成功后芯片离开下载模式、
下一条 BLFlashCommand 握手失败的问题。

由 chips/bl616cl/build/Makefile 的 flash / flash-only recipe 调用，
也可单独执行。
"""

import argparse
import os
import shutil
import subprocess
import sys
import tempfile
import time

TABLE_LEN = 0x134
TABLE_GAP = 0x1000
READ_LEN = TABLE_GAP + TABLE_LEN


def run(cmd: list, quiet: bool = True, attempts: int = 3,
        delay: float = 1.0) -> str:
    last = None
    for i in range(attempts):
        proc = subprocess.run(cmd, stdout=subprocess.PIPE,
                              stderr=subprocess.STDOUT, text=True)
        if proc.returncode == 0:
            if not quiet and proc.stdout:
                print(proc.stdout)
            return proc.stdout
        last = proc
        if i + 1 < attempts:
            print("重试 %d/%d: %s" % (i + 1, attempts, " ".join(cmd)))
            time.sleep(delay)
    if last is not None and last.stdout:
        print(last.stdout)
    raise SystemExit("FAIL: %s" % " ".join(cmd))


def main() -> int:
    parser = argparse.ArgumentParser(description="BL616CL 双分区表回读校验")
    parser.add_argument("--tool", required=True, help="BLFlashCommand 路径")
    parser.add_argument("--port", required=True, help="串口，如 /dev/ttyACM0")
    parser.add_argument("--baud", default="2000000", help="烧录波特率")
    parser.add_argument("--chip", default="bl616cl", help="芯片名")
    parser.add_argument("--cpu-id", default="", help="CPU ID，可为空")
    parser.add_argument("--check", required=True, help="check_ptable.py 路径")
    args = parser.parse_args()

    base = [
        args.tool,
        "--interface=uart",
        "--baudrate=%s" % args.baud,
        "--port=%s" % args.port,
        "--chipname=%s" % args.chip,
        "--cpu_id=%s" % args.cpu_id,
    ]

    print("回读 0xE000/0xF000 分区表...")
    tmp = tempfile.mkdtemp(prefix="axk_ptable_")
    try:
        combined = os.path.join(tmp, "tables.bin")
        run(base + ["--read", "--flash", "--start", "0xE000",
                    "--len", "0x%X" % READ_LEN, "--file", combined])

        with open(combined, "rb") as stream:
            blob = stream.read()
        if len(blob) < READ_LEN:
            print("FAIL: 分区表回读长度不足（%d < %d）" % (len(blob), READ_LEN))
            return 1

        table0 = os.path.join(tmp, "table0.bin")
        table1 = os.path.join(tmp, "table1.bin")
        with open(table0, "wb") as stream:
            stream.write(blob[:TABLE_LEN])
        with open(table1, "wb") as stream:
            stream.write(blob[TABLE_GAP:TABLE_GAP + TABLE_LEN])

        check = subprocess.run(
            [sys.executable, args.check,
             "--table0", table0, "--table1", table1],
            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        print(check.stdout, end="")
        if check.returncode != 0:
            print("FAIL: 双分区表校验未通过")
            return 1
    finally:
        shutil.rmtree(tmp, ignore_errors=True)

    return 0


if __name__ == "__main__":
    sys.exit(main())
