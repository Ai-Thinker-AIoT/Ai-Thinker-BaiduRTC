#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
@file      check_ptable.py
@brief     BL616CL 两张分区表的一致性校验
@author    Master-Yang
@date      2026-10-30
@version   1.0.0

读取 0xE000 与 0xF000 两张分区表（各 308 字节），比较 FW 条目的活动槽、
两个固件槽地址与大小。两张表不一致时，引导程序可能按年龄选中旧表，
导致串口整片烧录后仍启动旧固件。

用法：
    python3 tools/check_ptable.py --table0 <0xE000.bin> --table1 <0xF000.bin>
"""

import argparse
import struct
import sys

TABLE_MAGIC = b"BFPT"
HEADER_LEN = 16
ENTRY_LEN = 36
FW_NAME = "FW"


def parse_table(path: str) -> dict:
    with open(path, "rb") as f:
        data = f.read()

    if len(data) < HEADER_LEN:
        raise ValueError("%s: 文件过短" % path)
    if data[:4] != TABLE_MAGIC:
        raise ValueError("%s: magic 不是 BFPT（实际 %r）" % (path, data[:4]))

    version, entry_cnt, age = struct.unpack_from("<HHI", data, 4)
    result = {
        "path": path,
        "version": version,
        "entry_cnt": entry_cnt,
        "age": age,
        "fw": None,
    }

    for i in range(entry_cnt):
        off = HEADER_LEN + i * ENTRY_LEN
        if off + ENTRY_LEN > len(data):
            break
        entry_type, device, active = struct.unpack_from("<BBB", data, off)
        name = data[off + 3:off + 12].split(b"\0")[0].decode("ascii", "replace")
        start0, start1 = struct.unpack_from("<II", data, off + 12)
        size0, size1 = struct.unpack_from("<II", data, off + 20)
        length, entry_age = struct.unpack_from("<II", data, off + 28)
        if name == FW_NAME:
            result["fw"] = {
                "type": entry_type,
                "device": device,
                "active": active,
                "start0": start0,
                "start1": start1,
                "size0": size0,
                "size1": size1,
                "len": length,
                "age": entry_age,
            }
            break

    return result


def describe(table: dict) -> str:
    fw = table["fw"]
    if fw is None:
        return "%s: 表年龄 %d，未找到 FW 条目" % (table["path"], table["age"])
    return ("%s: 表年龄 %d，FW 活动槽 %d，槽0=0x%X/0x%X，槽1=0x%X/0x%X，"
            "镜像长度 %d" % (
                table["path"], table["age"], fw["active"],
                fw["start0"], fw["size0"], fw["start1"], fw["size1"],
                fw["len"]))


def main() -> int:
    parser = argparse.ArgumentParser(description="BL616CL 双分区表一致性校验")
    parser.add_argument("--table0", required=True, help="0xE000 读回文件")
    parser.add_argument("--table1", required=True, help="0xF000 读回文件")
    args = parser.parse_args()

    try:
        t0 = parse_table(args.table0)
        t1 = parse_table(args.table1)
    except (OSError, ValueError) as exc:
        print("FAIL: %s" % exc)
        return 1

    print(describe(t0))
    print(describe(t1))

    fw0, fw1 = t0["fw"], t1["fw"]
    if fw0 is None or fw1 is None:
        print("FAIL: 至少一张表缺少 FW 条目")
        return 1

    keys = ("active", "start0", "start1", "size0", "size1", "len")
    diff = [k for k in keys if fw0[k] != fw1[k]]
    if diff:
        print("FAIL: 两张表的 FW 条目不一致，字段: %s" % ", ".join(diff))
        return 1

    if t0["entry_cnt"] != t1["entry_cnt"]:
        print("FAIL: 两张表的条目数不一致")
        return 1

    print("PASS: 两张表的活动槽、固件槽地址/大小、镜像长度一致")
    return 0


if __name__ == "__main__":
    sys.exit(main())
