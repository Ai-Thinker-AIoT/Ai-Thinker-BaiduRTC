#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
BL616CL + 7014 固定编译、烧录与串口复位工作流。

测试工具：通过 SeaHi Serial MCP 操作串口，不随固件发布。

顺序：
    build -> 关闭 MCP 控制台监控 -> 烧录（不依赖烧录工具的 reset）
    -> 打开 115200 监控 -> DTR 保持置位 -> RTS 500 ms 后释放 -> 抓新增启动日志

MCP URL（含 token）只从环境变量 SEAHI_MCP_URL 读取，不写入仓库。
端口用参数覆盖：--console-port 控制台（默认 /dev/ttyACM0）、--flash-port 烧录口（默认 /dev/ttyACM0）。

示例：
    export SEAHI_MCP_URL='http://127.0.0.1:7777/mcp?token=...'
    python3 tools/axk_7014_workflow.py
    python3 tools/axk_7014_workflow.py --skip-build --skip-flash   # 只复位+抓日志
    python3 tools/axk_7014_workflow.py --monitor-only
"""

import argparse
import json
import os
import subprocess
import sys
import time
import urllib.error
import urllib.request
from pathlib import Path


class Mcp:
    def __init__(self, url: str):
        self.url = url
        self.sid = None

    def _post(self, method: str, params=None, req_id=1):
        body = {"jsonrpc": "2.0", "id": req_id, "method": method}
        if params is not None:
            body["params"] = params
        headers = {
            "Content-Type": "application/json",
            "Accept": "application/json, text/event-stream",
        }
        if self.sid:
            headers["Mcp-Session-Id"] = self.sid
        req = urllib.request.Request(
            self.url, data=json.dumps(body).encode(), headers=headers
        )
        with urllib.request.urlopen(req, timeout=30) as resp:
            self.sid = resp.headers.get("mcp-session-id") or self.sid
            return json.load(resp)

    def notify(self, method: str, params=None):
        body = {"jsonrpc": "2.0", "method": method}
        if params is not None:
            body["params"] = params
        headers = {
            "Content-Type": "application/json",
            "Accept": "application/json, text/event-stream",
        }
        if self.sid:
            headers["Mcp-Session-Id"] = self.sid
        req = urllib.request.Request(
            self.url, data=json.dumps(body).encode(), headers=headers
        )
        with urllib.request.urlopen(req, timeout=30) as resp:
            self.sid = resp.headers.get("mcp-session-id") or self.sid
            resp.read()

    def init(self):
        self._post(
            "initialize",
            {
                "protocolVersion": "2025-06-18",
                "capabilities": {},
                "clientInfo": {"name": "axk-7014-workflow", "version": "1.0"},
            },
        )
        self.notify("notifications/initialized")

    def call(self, name: str, args: dict, retry=True):
        try:
            r = self._post("tools/call", {"name": name, "arguments": args}, 10)
        except urllib.error.HTTPError as exc:
            if exc.code == 404 and retry:
                self.sid = None
                self.init()
                return self.call(name, args, retry=False)
            raise
        result = r.get("result", {})
        if result.get("isError"):
            text = result.get("content", [{}])[0].get("text", "")
            raise RuntimeError(f"{name} failed: {text}")
        return result

    def text(self, name: str, args: dict):
        result = self.call(name, args)
        content = result.get("content") or []
        if content:
            return content[0].get("text", "")
        return json.dumps(result, ensure_ascii=False)


def run(cmd, cwd):
    print("+", " ".join(cmd), flush=True)
    subprocess.run(cmd, cwd=cwd, check=True)


def last_rx_seq(mcp: Mcp, pane: str) -> int:
    result = mcp.call(
        "serial_get_output",
        {"pane": pane, "direction": "rx", "format": "json", "lines": 1},
    )
    items = result.get("structuredContent", {}).get("items", [])
    return int(items[-1]["seq"]) if items else 0


def main():
    parser = argparse.ArgumentParser(description="BL616CL/7014 编译、烧录、串口复位工作流")
    parser.add_argument("--mcp-url", default=os.environ.get("SEAHI_MCP_URL"))
    parser.add_argument("--worktree", default=str(Path(__file__).resolve().parents[1]))
    parser.add_argument("--chip", default="bl616cl")
    parser.add_argument("--console-pane", default="wsl", help="MCP 串口分栏名（测试默认 wsl）")
    parser.add_argument("--console-port", default="/dev/ttyACM0")
    parser.add_argument("--console-baud", type=int, default=115200)
    parser.add_argument("--flash-port", default="/dev/ttyACM0")
    parser.add_argument("--flash-baud", type=int, default=2000000)
    parser.add_argument("--flash-tool", default=None)
    parser.add_argument("--config", default=None)
    parser.add_argument("--rts-ms", type=int, default=500)
    parser.add_argument("--boot-wait", type=float, default=5.0)
    parser.add_argument("--build-jobs", type=int, default=8)
    parser.add_argument("--skip-build", action="store_true")
    parser.add_argument("--skip-flash", action="store_true")
    parser.add_argument("--monitor-only", action="store_true")
    args = parser.parse_args()

    if not args.mcp_url:
        parser.error("缺少 MCP URL：设置 SEAHI_MCP_URL 或传 --mcp-url")
    if args.monitor_only:
        args.skip_build = True
        args.skip_flash = True

    worktree = Path(args.worktree)
    flash_tool = Path(args.flash_tool) if args.flash_tool else (
        worktree / "vendor/bouffalo_sdk/tools/bflb_tools/bouffalo_flash_cube/BLFlashCommand-ubuntu"
    )
    config = Path(args.config) if args.config else (
        worktree / f"chips/{args.chip}/build/flash_prog_cfg.gen.ini"
    )

    mcp = Mcp(args.mcp_url)
    mcp.init()
    status = mcp.call("mcp_status", {})
    if status.get("structuredContent", {}).get("readOnly"):
        raise SystemExit("MCP 处于只读模式，请先在串口助手弹窗关闭只读")

    if not args.skip_flash:
        if not flash_tool.is_file():
            raise SystemExit(f"找不到烧录工具: {flash_tool}")
        if not config.is_file():
            raise SystemExit(f"找不到烧录配置: {config}")

    if not args.skip_build:
        run(["make", f"CHIP={args.chip}", f"-j{args.build_jobs}"], worktree)

    if not args.skip_flash:
        # 单读端纪律：先关闭 MCP 控制台分栏，再让烧录工具独占串口。
        print(mcp.text("serial_close", {"pane": args.console_pane}), flush=True)
        run(
            [
                str(flash_tool),
                "--interface=uart",
                f"--baudrate={args.flash_baud}",
                f"--port={args.flash_port}",
                f"--chipname={args.chip}",
                "--cpu_id=",
                f"--config={config}",
            ],
            worktree,
        )

    print(
        mcp.text(
            "serial_open",
            {
                "pane": args.console_pane,
                "port": args.console_port,
                "baud": args.console_baud,
            },
        ),
        flush=True,
    )
    mcp.call(
        "serial_set_lines",
        {"pane": args.console_pane, "dtr": True, "rts": False},
    )
    time.sleep(0.2)
    seq = last_rx_seq(mcp, args.console_pane)
    state = mcp.call("serial_get_state", {"pane": args.console_pane})
    channel = (
        state.get("structuredContent", {})
        .get("logChannels", {})
        .get("rx")
    )

    # 复位：DTR 保持置位，RTS 保持至少 200 ms；固定 500 ms。
    mcp.call(
        "serial_set_lines",
        {"pane": args.console_pane, "dtr": True, "rts": True},
    )
    time.sleep(args.rts_ms / 1000.0)
    mcp.call(
        "serial_set_lines",
        {"pane": args.console_pane, "dtr": True, "rts": False},
    )
    time.sleep(args.boot_wait)

    if channel:
        tail = mcp.text(
            "log_tail",
            {"channel": channel, "format": "text", "lines": 200, "sinceSeq": seq},
        )
    else:
        tail = mcp.text(
            "serial_get_output",
            {"pane": args.console_pane, "direction": "rx", "format": "text", "lines": 120},
        )
    print(tail, flush=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
