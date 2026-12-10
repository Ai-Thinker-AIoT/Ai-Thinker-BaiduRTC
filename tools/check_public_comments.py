#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""公开前注释与文案扫描。

只输出命中的候选行，不要求人工通读整个仓库。默认扫描公开导出范围；
``--scope all`` 扫描全部自有代码，``--changed`` 只扫当前改动，
``--strict`` 在 BLOCK 命中时返回 1。

用法：
    python3 tools/check_public_comments.py
    python3 tools/check_public_comments.py --scope all
    python3 tools/check_public_comments.py --changed
    python3 tools/check_public_comments.py --strict --json
"""

import argparse
import json
import re
import subprocess
import sys
from pathlib import Path

TEXT_SUFFIXES = {
    ".c", ".h", ".md", ".py", ".sh", ".mk", ".html", ".js", ".css",
    ".txt", ".cmake", ".yml", ".yaml",
}

PUBLIC_ROOTS = [
    "app", "core", "modules", "features", "components",
    "chips/bl602/hal", "chips/bl602/config",
    "chips/bl616cl/hal", "chips/bl616cl/config", "chips/bl616cl/build",
    "tools", "README.md", "docs/development-setup.md",
    "docs/development-setup.zh.md", "docs/README.md",
]
ALL_ROOTS = PUBLIC_ROOTS + ["private"]

SKIP_PARTS = {"sdk", "vendor", "build", "build_out", "opus", ".git"}
SKIP_NAMES = {"CHANGELOG.md", "check_public_comments.py"}

# (规则, 级别, 正则)
RULES = [
    ("time", "BLOCK", re.compile(r"\b\d{1,2}:\d{2}:\d{2}\b")),
    ("date", "BLOCK", re.compile(r"20\d{2}-\d{2}-\d{2}")),
    ("issue-id", "BLOCK", re.compile(r"\b[BTDRP]\d{3}\b")),
    ("private-doc", "BLOCK", re.compile(
        r"docs/(计划清单|测试资产|工作台账|交接文档|原理手册|ai-workflow|维护手册)")),
    ("internal-url", "BLOCK", re.compile(
        r"e\.coding\.net|alidocs\.dingtalk|dingtalk\.com")),
    ("email", "BLOCK", re.compile(r"[A-Za-z0-9._%+-]+@[A-Za-z0-9.-]+\.[A-Za-z]{2,}")),
    ("test-credential", "BLOCK", re.compile(r"FAE@|fae\d{6,}|QZK")),
    ("debug-marker", "BLOCK", re.compile(r"\[DEBUG-|\[DBG-")),
    ("narrative", "REVIEW", re.compile(
        r"用户明确|用户确认|我们|咱们|台架|抓包|当时|后来|之前版本")),
    ("measured", "REVIEW", re.compile(r"实测")),
    ("todo", "REVIEW", re.compile(r"\bTODO\b|\bFIXME\b|\bXXX\b")),
]

ALLOWLIST_FILE = Path(__file__).with_name("public-comment-allowlist.txt")


def load_allowlist():
    if not ALLOWLIST_FILE.is_file():
        return []
    lines = []
    for line in ALLOWLIST_FILE.read_text(encoding="utf-8").splitlines():
        line = line.strip()
        if line and not line.startswith("#"):
            lines.append(line)
    return lines


def is_skipped(path):
    return (path.suffix not in TEXT_SUFFIXES or path.name in SKIP_NAMES or
            any(part in SKIP_PARTS for part in path.parts))


def iter_files(root):
    p = Path(root)
    if p.is_file():
        if not is_skipped(p):
            yield p
        return
    if not p.is_dir():
        return
    for f in p.rglob("*"):
        if f.is_file() and not is_skipped(f):
            yield f


def changed_files():
    try:
        out = subprocess.check_output(
            ["git", "diff", "--name-only", "--diff-filter=ACMRT", "HEAD"],
            text=True, stderr=subprocess.DEVNULL)
        out += "\n" + subprocess.check_output(
            ["git", "ls-files", "--others", "--exclude-standard"],
            text=True, stderr=subprocess.DEVNULL)
    except (OSError, subprocess.CalledProcessError):
        return
    for line in out.splitlines():
        p = Path(line.strip())
        if line.strip() and p.is_file() and not is_skipped(p):
            yield p


def scan(scope, allowlist, changed=False):
    paths = changed_files() if changed else (
        f for root in (ALL_ROOTS if scope == "all" else PUBLIC_ROOTS)
        for f in iter_files(root))
    hits = []
    for path in paths:
        try:
            lines = path.read_text(encoding="utf-8", errors="ignore").splitlines()
        except OSError:
            continue
        for lineno, line in enumerate(lines, 1):
            if "@date" in line:
                continue
            if any(token in line for token in allowlist):
                continue
            for rule, severity, regex in RULES:
                if regex.search(line):
                    hits.append({
                        "path": str(path),
                        "line": lineno,
                        "rule": rule,
                        "severity": severity,
                        "text": line.strip(),
                    })
                    break
    return hits


def main():
    parser = argparse.ArgumentParser(description="扫描公开前注释与文案候选")
    parser.add_argument("--scope", choices=["public", "all"], default="public")
    parser.add_argument("--changed", action="store_true", help="只扫当前 git 改动与未跟踪文件")
    parser.add_argument("--strict", action="store_true", help="有 BLOCK 命中时返回 1")
    parser.add_argument("--json", action="store_true", help="输出 JSON")
    args = parser.parse_args()

    hits = scan(args.scope, load_allowlist(), args.changed)
    if args.json:
        print(json.dumps(hits, ensure_ascii=False, indent=2))
    else:
        for h in hits:
            print(f"[{h['severity']}] {h['path']}:{h['line']} "
                  f"({h['rule']}) {h['text']}")

    blocks = sum(1 for h in hits if h["severity"] == "BLOCK")
    reviews = len(hits) - blocks
    mode = "changed" if args.changed else args.scope
    print(f"\nBLOCK={blocks} REVIEW={reviews} scope={mode}", file=sys.stderr)
    if args.strict and blocks:
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
