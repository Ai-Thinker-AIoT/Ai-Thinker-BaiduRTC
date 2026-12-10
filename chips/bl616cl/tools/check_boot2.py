#!/usr/bin/env python3
"""构建前校验 boot2 的 SHA256，防止 vendor 子模块路径被换成另一版。

M64P 原版：5db40a7b3dde93058f596d003099032edc692e7b21e0aee4df664bc91481d0f8
M64L（含 0x464016 表项）：01e1121f2fdfff4553064eaa52a086ca1cb039a82fb3f06976665e4fadc8facd

用法：check_boot2.py <boot2.bin> <期望 SHA256>
"""

import hashlib
import sys


def sha256_of(path):
    digest = hashlib.sha256()
    with open(path, "rb") as stream:
        for chunk in iter(lambda: stream.read(65536), b""):
            digest.update(chunk)
    return digest.hexdigest()


def main():
    if len(sys.argv) != 3:
        print("用法：check_boot2.py <boot2.bin> <期望 SHA256>", file=sys.stderr)
        return 2

    path, expected = sys.argv[1], sys.argv[2].lower()
    try:
        actual = sha256_of(path)
    except OSError as exc:
        print("[AXK][BUILD] 读取 boot2 失败：%s" % exc, file=sys.stderr)
        return 1

    if actual != expected:
        print("[AXK][BUILD] boot2 SHA 不符：%s" % actual, file=sys.stderr)
        print("[AXK][BUILD] 期望：%s" % expected, file=sys.stderr)
        print("[AXK][BUILD] 检查 %s" % path, file=sys.stderr)
        return 1

    print("[AXK][BUILD] boot2 校验通过：%s" % actual)
    return 0


if __name__ == "__main__":
    sys.exit(main())
