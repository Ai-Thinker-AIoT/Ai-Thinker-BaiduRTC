#!/usr/bin/env python3
"""UART-MCP MCU 模拟器：验证 616CL 的 mcp_set 下发与应答闭环。

用法：
  tools/mcp_mcu_sim.py --port /dev/ttyACM0 --mode 1
  tools/mcp_mcu_sim.py --port /dev/ttyACM0 --mode 1 --fail-every 5
  tools/mcp_mcu_sim.py --port /dev/ttyACM0 --mode 1 --timeout-every 3
  tools/mcp_mcu_sim.py --port /dev/ttyACM0 --mode 1 --log /tmp/mcp_sim.log

行为：
- 启动时可选发 `mcp-mode 1`，并按 emMCP 格式注册 12 个工具（cmd/cmd_id）；
- 逐行过滤 AI 板输出的 `mcp_set`，校验 tools/cmd/cmd_id 与本表一致；
- 默认立即回 `mcp-responsive true`；可注入 false（--fail-every）或不应答
  （--timeout-every），用于验证失败词条与 5 秒超时路径；
- 控制台打印每条命令与应答，可选写入日志文件。

注意：模拟器独占串口，运行前先关闭串口面板/抓取进程。
"""

import argparse
import json
import os
import sys
import time

import serial

# 41 条词表中 2-40 的映射：tool -> cmd -> 命令 ID
# 顺序与离线动作表一致。
CMD_TABLE = {
    "light": {"on": 2, "off": 3},
    "air_conditioner": {"on": 4, "off": 5, "temp_up": 6, "temp_down": 7,
                        "cool": 8, "heat": 9},
    "fan": {"on": 10, "off": 11, "oscillate_on": 12, "oscillate_off": 13,
            "speed_up": 14, "speed_down": 15},
    "curtain": {"open": 16, "close": 17},
    "door_lock": {"open": 18, "close": 19},
    "tv": {"on": 20, "off": 21},
    "robot_vacuum": {"start": 22, "stop": 23},
    "socket": {"on": 24, "off": 25},
    "music": {"play": 26, "pause": 27, "next": 28, "prev": 29},
    "mode": {"bluetooth": 30, "dialog": 31},
    "volume": {"volume_up": 32, "volume_down": 33},
    "toilet": {"seat_open": 34, "seat_close": 35, "flush": 36,
               "hip_wash": 37, "female_wash": 38, "dry": 39,
               "stop_wash": 40},
}

# 工具描述只用于构造注册 JSON；emMCP 按 tools 名称精确匹配，不解析描述。
TOOL_DESC = {
    "light": "灯光开关",
    "air_conditioner": "空调控制",
    "fan": "风扇控制",
    "curtain": "窗帘控制",
    "door_lock": "门锁控制",
    "tv": "电视控制",
    "robot_vacuum": "扫地机器人控制",
    "socket": "插座控制",
    "music": "音乐播放控制（预留）",
    "mode": "设备工作模式切换",
    "volume": "音量控制（预留）",
    "toilet": "智能马桶控制",
}


def build_tools():
    """按 emMCP 注册格式构造 12 个工具（data.tools 数组）。"""
    tools = []
    for name, cmds in CMD_TABLE.items():
        tools.append({
            "name": name,
            "description": TOOL_DESC[name],
            "inputSchema": {
                "type": "object",
                "properties": {
                    "cmd": {
                        "type": "string",
                        "description": "动作名：" + "/".join(cmds.keys()),
                    },
                    "cmd_id": {
                        "type": "number",
                        "description": "命令 ID",
                    },
                },
                "required": ["cmd", "cmd_id"],
            },
        })
    return tools


def build_registration():
    """构造 mcp-tool 注册行（单行紧凑 JSON，带 CLI 命令前缀）。"""
    payload = {
        "role": "MCU",
        "msgType": "MCP",
        "data": {"tools": build_tools()},
    }
    body = json.dumps(payload, ensure_ascii=False, separators=(",", ":"))
    return "mcp-tool " + body


class Sim:
    def __init__(self, ser, args):
        self.ser = ser
        self.args = args
        self.seq = 0
        self.ok_count = 0
        self.fail_count = 0
        self.timeout_count = 0
        self.invalid_count = 0
        self.log_file = open(args.log, "a", encoding="utf-8") if args.log else None

    def close(self):
        if self.log_file:
            self.log_file.close()

    def log(self, text):
        line = "[%s] %s" % (time.strftime("%H:%M:%S"), text)
        print(line, flush=True)
        if self.log_file:
            self.log_file.write(line + "\n")
            self.log_file.flush()

    def send_line(self, line):
        self.ser.write((line + "\r\n").encode("utf-8"))
        self.ser.flush()

    def send_registration(self):
        line = build_registration()
        self.log("注册 12 个工具（%d 字节）：%s" % (len(line), line))
        if len(line) >= 4096:
            self.log("警告：注册行超过 4 KB，会被 616CL CLI 截断")
        self.send_line(line)

    def parse_line(self, line):
        """处理一行串口输出；返回 False 表示收到退出信号。"""
        line = line.strip("\r\n\x00")
        if not line:
            return True
        if '"msgType":"mcp_set"' not in line:
            if self.args.verbose and line.startswith("{"):
                self.log("RX " + line)
            return True

        self.seq += 1
        try:
            msg = json.loads(line)
        except json.JSONDecodeError as exc:
            self.invalid_count += 1
            self.log("解析失败(%s)：%s" % (exc, line))
            return True

        tool = msg.get("tools")
        data = msg.get("data") or {}
        cmd = data.get("cmd")
        cmd_id = data.get("cmd_id")
        desc = "tool=%s cmd=%s cmd_id=%s" % (tool, cmd, cmd_id)

        expected = CMD_TABLE.get(tool, {}).get(cmd)
        if expected is None:
            self.invalid_count += 1
            self.log("#%d 未知 tool/cmd：%s" % (self.seq, desc))
            self.respond(False, desc)
            return True
        if cmd_id != expected:
            self.invalid_count += 1
            self.log("#%d cmd_id 不匹配（期望 %d）：%s"
                     % (self.seq, expected, desc))
            self.respond(False, desc)
            return True

        self.log("#%d %s" % (self.seq, desc))

        if self.args.timeout_every and self.seq % self.args.timeout_every == 0:
            self.timeout_count += 1
            self.log("#%d 注入超时：不应答" % self.seq)
            return True
        if self.args.fail_every and self.seq % self.args.fail_every == 0:
            self.respond(False, desc)
            return True
        self.respond(True, desc)
        return True

    def respond(self, ok, desc):
        value = "true" if ok else "false"
        line = ('mcp-responsive {"role":"MCU","msgType":"status",'
                '"data":"%s"}' % value)
        if self.args.delay_ms > 0:
            time.sleep(self.args.delay_ms / 1000.0)
        self.send_line(line)
        if ok:
            self.ok_count += 1
        else:
            self.fail_count += 1
        self.log("#%d 应答 %s（%s）" % (self.seq, value, desc))

    def summary(self):
        self.log("汇总：命令 %d 条，true %d，false %d，超时 %d，异常 %d"
                 % (self.seq, self.ok_count, self.fail_count,
                    self.timeout_count, self.invalid_count))


def main():
    ap = argparse.ArgumentParser(description="UART-MCP MCU 模拟器")
    ap.add_argument("--port",
                    default=os.environ.get("AXK_SERIAL_PORT", "/dev/ttyACM0"),
                    help="串口设备，默认 $AXK_SERIAL_PORT 或 /dev/ttyACM0")
    ap.add_argument("--baud", type=int, default=115200)
    ap.add_argument("--mode", choices=("0", "1"), default=None,
                    help="启动时发送 mcp-mode N 切换路径")
    ap.add_argument("--no-tools", action="store_true",
                    help="不发送 mcp-tool 注册")
    ap.add_argument("--fail-every", type=int, default=0, metavar="N",
                    help="每 N 条命令回一次 false")
    ap.add_argument("--timeout-every", type=int, default=0, metavar="N",
                    help="每 N 条命令不应答（5 秒超时路径）")
    ap.add_argument("--delay-ms", type=int, default=0,
                    help="收到命令后延迟多少毫秒再应答")
    ap.add_argument("--log", default=None, help="日志文件（追加写）")
    ap.add_argument("--duration", type=float, default=0.0,
                    help="运行秒数；0=直到 Ctrl-C")
    ap.add_argument("--count", type=int, default=0,
                    help="收到 N 条 mcp_set 后退出；0=不限制")
    ap.add_argument("--verbose", action="store_true",
                    help="打印所有 JSON 行")
    args = ap.parse_args()

    try:
        ser = serial.Serial(args.port, args.baud, timeout=0.1)
    except serial.SerialException as exc:
        print("[sim] 打开 %s 失败：%s" % (args.port, exc), file=sys.stderr)
        return 2

    # 本板 DTR 高=运行、RTS 低=释放复位；RTS 置位会读不到字节。
    ser.setDTR(True)
    ser.setRTS(False)
    time.sleep(0.05)
    ser.reset_input_buffer()

    sim = Sim(ser, args)
    started = time.time()
    try:
        if args.mode is not None:
            sim.log("发送 mcp-mode %s" % args.mode)
            sim.send_line("mcp-mode " + args.mode)
            time.sleep(0.2)
        if not args.no_tools:
            sim.send_registration()
            time.sleep(0.3)

        buf = b""
        while True:
            if args.duration and time.time() - started >= args.duration:
                break
            data = ser.read(4096)
            if data:
                buf += data
                while b"\n" in buf:
                    raw, buf = buf.split(b"\n", 1)
                    line = raw.decode("utf-8", errors="replace")
                    if not sim.parse_line(line):
                        break
                if args.count and sim.seq >= args.count:
                    break
            else:
                time.sleep(0.01)
    except KeyboardInterrupt:
        pass
    finally:
        sim.summary()
        sim.close()
        ser.close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
