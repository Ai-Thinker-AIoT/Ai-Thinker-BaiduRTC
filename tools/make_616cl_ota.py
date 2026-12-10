#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
@file      make_616cl_ota.py
@brief     BL616CL 联网 OTA 平台包生成与校验
@author    Master-Yang
@date      2026-10-29
@version   1.0.0

平台包格式：169 字节 ai_pack_head（协议版本 5 B + 芯片标识 4 B + 固件 MD5 32 B
ASCII + 下载地址 128 B）后接固件本体。包头不含固件版本；--version 是上传平台
使用的版本标签，必须与固件 FW_VERSION 一致，且只允许 X.Y。

用法：
    python3 tools/make_616cl_ota.py --payload <app.bin> --version 1.1 \
        --output <ota.bin>
    python3 tools/make_616cl_ota.py --check --payload <app.bin> \
        --version 1.1 --output <ota.bin>
"""

import argparse
import hashlib
import re
import sys
from pathlib import Path

HEAD_LEN = 169
URL_LEN = 128


def build_head(payload: bytes) -> bytes:
    """按平台格式生成 169 字节包头。"""
    md5_hex = hashlib.md5(payload).hexdigest().upper().encode("ascii")
    if len(md5_hex) != 32:
        raise ValueError("md5 hex length error")
    head = b"V1.0\x00" + b"UNKN" + md5_hex + b"\x00" * URL_LEN
    if len(head) != HEAD_LEN:
        raise ValueError("head length error: %d" % len(head))
    return head


def read_bytes(path, label, hint):
    """读取文件；缺失或不可读时给出可执行的提示。"""
    try:
        return Path(path).read_bytes()
    except FileNotFoundError:
        print("ERROR: %s 不存在：%s" % (label, path), file=sys.stderr)
        print("       %s" % hint, file=sys.stderr)
        return None
    except OSError as exc:
        print("ERROR: 读取 %s 失败：%s" % (label, exc), file=sys.stderr)
        return None


def main() -> int:
    parser = argparse.ArgumentParser(description="BL616CL 联网 OTA 平台包")
    parser.add_argument("--payload", required=True, help="固件本体 axk_bl616cl.bin")
    parser.add_argument("--version", required=True,
                        help="平台包版本标签（X.Y），必须与固件 FW_VERSION 一致；不写入包头")
    parser.add_argument("--output", required=True, help="输出平台包")
    parser.add_argument("--check", action="store_true", help="只校验不写文件")
    args = parser.parse_args()

    if not re.fullmatch(r"[0-9]+\.[0-9]+", args.version):
        print("ERROR: --version 只允许 X.Y 形式（如 1.1）；X.Y.Z 会导致 OTA 版本比较异常",
              file=sys.stderr)
        return 2

    payload = read_bytes(args.payload, "固件本体",
                         "先执行 make CHIP=bl616cl（或 make release VERSION=1.1）")
    if payload is None:
        return 1

    head = build_head(payload)
    package = head + payload

    if args.check:
        current = read_bytes(args.output, "OTA 包",
                             "先执行 make CHIP=bl616cl 616cl-ota VERSION=1.1")
        if current is None:
            return 1
        if current == package:
            print("UP TO DATE: %s (%d bytes)" % (args.output, len(current)))
            print("version: %s body_md5: %s" %
                  (args.version, hashlib.md5(payload).hexdigest().upper()))
            return 0
        print("STALE: %s does not match payload" % args.output)
        return 1

    with open(args.output, "wb") as f:
        f.write(package)

    print("package: %s" % args.output)
    print("version: %s" % args.version)
    print("payload: %d bytes" % len(payload))
    print("package: %d bytes" % len(package))
    print("body_md5: %s" % hashlib.md5(payload).hexdigest())
    print("package_sha256: %s" % hashlib.sha256(package).hexdigest())
    return 0


if __name__ == "__main__":
    sys.exit(main())
