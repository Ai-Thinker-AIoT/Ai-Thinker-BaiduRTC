#!/usr/bin/env python3
"""生成或校验 JL7014 串口 OTA 包（ASCII 头 + db_update_data.bin）。

头格式（空格分隔，末尾留一个空格）：
    AXK VOICE VB7014 <version>[+<build>] <MD5> <length:8hex> <crc:4hex> VB7014

version 是包的基础版本；build 是 7014 构建标识（1~8 位十六进制），可选。
带 build 时，主机上电会查询 7014 运行固件的构建标识并与包头比对；旧包不带
build，仍按版本比较。version 与 build 合计不超过 15 字符，以适配主机侧
16 字节版本缓冲。

主机 uart_ota_task 按头长跳过包头，从 media 读取载荷；模组用 CRC16-CCITT
校验载荷。CRC 初值默认 0x0000，实机返回 0x88 时改用 0xFFFF 重新生成。

包按版本入库：chips/bl616cl/7014_update/7014_ota_<version>.bin，
版本清单在 chips/bl616cl/7014_update/version.txt。

用法：
  python3 tools/make_7014_ota.py --version 1.0.24 --payload <db_update_data.bin>
  python3 tools/make_7014_ota.py --version 1.0.24 --build-id 2B661DB5 --payload <db_update_data.bin>
  python3 tools/make_7014_ota.py --check --version 1.0.24 --payload <db_update_data.bin> --output <包>
  python3 tools/make_7014_ota.py --check-package --version 1.0.24 --output <包>
"""

import argparse
import hashlib
import os
import re
import sys

HEADER_RE = re.compile(
    rb"AXK VOICE VB7014 (\S+) ([0-9A-Fa-f]{32}) ([0-9A-Fa-f]{8}) ([0-9A-Fa-f]{4}) VB7014 "
)


def crc16_ccitt(data, init=0x0000):
    crc = init & 0xFFFF
    for byte in data:
        crc ^= byte << 8
        for _ in range(8):
            if crc & 0x8000:
                crc = ((crc << 1) ^ 0x1021) & 0xFFFF
            else:
                crc = (crc << 1) & 0xFFFF
    return crc


def default_output(version):
    return f"chips/bl616cl/7014_update/7014_ota_{version}.bin"


def split_version(header_version):
    base, sep, build = header_version.partition("+")
    return base, build if sep else ""


def check_package(path, expect_version, media_limit, expect_build=None):
    try:
        image = open(path, "rb").read()
    except FileNotFoundError:
        print(f"PACKAGE MISSING: {path}")
        return 1

    match = HEADER_RE.match(image)
    if match is None:
        print(f"PACKAGE INVALID: {path} 头部格式不是 AXK VOICE VB7014")
        return 1

    header_version = match.group(1).decode("ascii")
    version, build = split_version(header_version)
    md5 = match.group(2).decode("ascii").upper()
    length = int(match.group(3), 16)
    crc = int(match.group(4), 16)
    payload = image[match.end():]

    if len(payload) != length:
        print(f"PACKAGE INVALID: {path} 载荷长度 {len(payload)} != 头里的 {length}")
        return 1
    if hashlib.md5(payload).hexdigest().upper() != md5:
        print(f"PACKAGE INVALID: {path} MD5 不匹配")
        return 1
    crc_zero = crc16_ccitt(payload, 0x0000)
    crc_ffff = crc16_ccitt(payload, 0xFFFF)
    if crc not in (crc_zero, crc_ffff):
        print(f"PACKAGE INVALID: {path} CRC 0x{crc:04X} 与载荷不符")
        return 1
    if len(image) > media_limit:
        print(f"PACKAGE INVALID: {path} 大小 {len(image)} 超过 media 上限 {media_limit}")
        return 1
    if expect_version is not None and version != expect_version:
        print(f"PACKAGE INVALID: {path} 头版本 {version} != 版本清单 {expect_version}")
        return 1
    if expect_build is not None and build.upper() != expect_build.upper():
        print(f"PACKAGE INVALID: {path} 头构建标识 {build or '-'} != 期望 {expect_build}")
        return 1

    init = "0x0000" if crc == crc_zero else "0xFFFF"
    print(
        f"PACKAGE OK: {path} ({len(image)} bytes) version={version} "
        f"build={build or '-'} length={length} md5={md5} "
        f"crc=0x{crc:04X} (init {init})"
    )
    return 0


def main():
    parser = argparse.ArgumentParser(description="生成或校验 JL7014 串口 OTA 包")
    parser.add_argument("--payload", default=None,
                        help="原始 db_update_data.bin；生成/对比时必填")
    parser.add_argument("--output", default=None,
                        help="包路径；默认按版本生成 7014_ota_<version>.bin")
    parser.add_argument("--version", default=None,
                        help="包基础版本；生成/对比时必填，校验包时用于与头比对")
    parser.add_argument("--build-id", default=None,
                        help="7014 构建标识（1~8 位十六进制）；可选，写入头版本后缀")
    parser.add_argument("--crc-init", type=lambda value: int(value, 0), default=0)
    parser.add_argument("--media-limit", type=lambda value: int(value, 0), default=987136)
    parser.add_argument("--check", action="store_true",
                        help="只比对现有包是否与原始载荷一致，不写文件")
    parser.add_argument("--check-package", action="store_true",
                        help="只校验已入库包的头、长度、MD5、CRC 与 media 上限")
    args = parser.parse_args()

    if args.output is None:
        if args.version is None:
            parser.error("未给 --output 时必须给 --version")
        args.output = default_output(args.version)

    if args.check_package:
        return check_package(args.output, args.version, args.media_limit,
                             args.build_id)

    if args.payload is None:
        parser.error("生成/对比包时必须给 --payload")
    if args.version is None:
        parser.error("生成/对比包时必须给 --version")

    header_version = args.version
    if args.build_id is not None:
        if re.fullmatch(r"[0-9A-Fa-f]{1,8}", args.build_id) is None:
            parser.error("--build-id 必须是 1~8 位十六进制字符")
        if len(args.version) + 1 + len(args.build_id) > 15:
            parser.error("--version 与 --build-id 合计不能超过 15 字符")
        header_version = f"{args.version}+{args.build_id.upper()}"

    data = open(args.payload, "rb").read()
    md5 = hashlib.md5(data).hexdigest().upper()
    crc = crc16_ccitt(data, args.crc_init)
    header = (
        f"AXK VOICE VB7014 {header_version} {md5} "
        f"{len(data):08X} {crc:04X} VB7014 "
    ).encode("ascii")
    image = header + data

    if len(image) > args.media_limit:
        raise SystemExit(
            f"package {len(image)} exceeds media limit {args.media_limit}"
        )

    if args.check:
        try:
            current = open(args.output, "rb").read()
        except FileNotFoundError:
            print(f"STALE: {args.output} missing")
            return 1
        if current != image:
            print(f"STALE: {args.output} does not match payload")
            print(f"expected sha256: {hashlib.sha256(image).hexdigest()}")
            print(f"actual   sha256: {hashlib.sha256(current).hexdigest()}")
            return 1
        print(f"UP TO DATE: {args.output} ({len(image)} bytes)")
        print(f"version: {args.version} crc: 0x{crc:04X}")
        return 0

    os.makedirs(os.path.dirname(args.output), exist_ok=True)
    with open(args.output, "wb") as fh:
        fh.write(image)

    print(f"payload : {args.payload} ({len(data)} bytes)")
    print(f"header  : {len(header)} bytes")
    print(f"package : {args.output} ({len(image)} bytes)")
    print(f"version : {header_version}")
    print(f"crc     : 0x{crc:04X} (init 0x{args.crc_init & 0xFFFF:04X})")
    print(f"md5     : {md5}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
