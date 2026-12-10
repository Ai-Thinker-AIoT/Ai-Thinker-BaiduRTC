#!/usr/bin/env python3
"""检查 BL616CL app 是否还在 OTA 备份槽内。

用法：python3 tools/check_flash_budget.py [--bin PATH] [--ota PATH]
退出码：0 在预算内；1 超限或产物缺失。
"""
import argparse
import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
DEFAULT_BIN = ROOT / "chips" / "bl616cl" / "build" / "build" / "build_out" / "axk_bl616cl.bin"
DEFAULT_OTA = ROOT / "chips" / "bl616cl" / "net_ota" / "axk_bl616cl_ota.bin"
SLOT = 0x168000          # 备份槽上限，见 partition_cfg_4M.toml 的 FW size1
OTA_OVERHEAD = 169       # 平台包在 app 之外的固定开销


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--bin", default=str(DEFAULT_BIN))
    ap.add_argument("--ota", default=str(DEFAULT_OTA))
    args = ap.parse_args()

    path = pathlib.Path(args.bin)
    if not path.exists():
        print("缺少 app 产物：%s" % path)
        return 1
    size = path.stat().st_size
    package = size + OTA_OVERHEAD
    margin = SLOT - package
    print("app=%d B，平台包=%d B，槽上限=%d B，余量=%d B" % (size, package, SLOT, margin))
    if margin < 0:
        print("超出 OTA 备份槽 %d B" % (-margin))
        return 1
    ota = pathlib.Path(args.ota)
    if ota.exists():
        print("现有 OTA 包=%d B" % ota.stat().st_size)
    return 0


if __name__ == "__main__":
    sys.exit(main())
