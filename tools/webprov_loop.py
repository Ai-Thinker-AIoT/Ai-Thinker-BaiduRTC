#!/usr/bin/env python3
"""网页配网闭环调试辅助：串口会话、AT 注入、关联设备热点、访问设备页面。

用途：在被调试板与开发机之间建立一条可反复执行的闭环——改代码后构建烧录、
起热点、用宿主机浏览器访问页面、从串口日志取证，无需人工在手机上操作。

背景（接线与调试器极性会决定用法，改动接线前需重新确认）：

- 若开发机为 WSL2 且没有无线网卡，需由宿主机的无线网卡关联设备热点，
  WSL 再经宿主机路由访问设备地址。
- 调试器控制线与模组启动脚相通。若调试器为**反相**极性，则 DTR 置位 + RTS 释放
  才会正常启动并输出日志；`serial` 子命令的默认值按此设置，换调试器需复测。

子命令：

  serial   常驻串口会话：日志落盘，AT 命令经 FIFO 注入（前台运行，按 Ctrl-C 结束）
  at       向已运行的串口会话注入一行 AT 命令
  cycle    取得一次全新可用链路（重启热点 + 关联），每次实验都从这里开始
  reset    脉冲复位线重启模组（需先停止 serial 会话，端口独占）
  join     让宿主机关联指定热点（设备为开放网络，无需密码）
  leave    断开宿主机的无线连接
  wifi     查看宿主机无线接口状态
  http     从本机访问设备页面接口（get/post/raw），打印状态码与正文

典型流程：

  python3 tools/webprov_loop.py serial --log /tmp/wp.log --fifo /tmp/wp.fifo &
  python3 tools/webprov_loop.py at "webprov start" --fifo /tmp/wp.fifo
  python3 tools/webprov_loop.py join AiPi-08AD
  python3 tools/webprov_loop.py http get /status
"""

import argparse
import gzip
import os
import subprocess
import sys
import time
import urllib.error
import urllib.request

DEFAULT_FIFO = "/tmp/axk_webprov.fifo"
DEFAULT_DEVICE = "192.168.169.1"

# 本调试器为反相极性：置位 DTR、释放 RTS 才有日志
DEFAULT_DTR = True
DEFAULT_RTS = False


def _stamp():
    return time.strftime("%H:%M:%S")


# ============================ serial / at ============================

def cmd_serial(args):
    import signal
    import serial  # 延迟导入：其余子命令不依赖 pyserial

    if os.path.exists(args.fifo):
        os.remove(args.fifo)
    os.mkfifo(args.fifo)

    log = open(args.log, "w", buffering=1)
    log.write("[%s] === 会话开始（打开端口会复位模组）===\n" % _stamp())
    fd = os.open(args.fifo, os.O_RDONLY | os.O_NONBLOCK)

    # 收到终止信号时走正常退出路径关闭端口：直接被杀会把 USB/IP 端点留在坏状态，
    # 之后打开该串口会阻塞，只能重新挂载设备才能恢复。
    stop = {"flag": False}

    def _on_signal(signum, frame):
        stop["flag"] = True

    signal.signal(signal.SIGTERM, _on_signal)
    signal.signal(signal.SIGINT, _on_signal)

    ser = serial.Serial(args.port, args.baud, timeout=0.2)
    ser.dtr = args.dtr
    ser.rts = args.rts
    time.sleep(0.3)
    if args.reset_on_open:
        # 烧录后模组停在下载等待态：只摆控制线不足以上电启动应用，需一次复位脉冲
        ser.rts = True
        time.sleep(0.15)
        ser.rts = False
        ser.dtr = args.dtr
    time.sleep(0.5)
    ser.reset_input_buffer()
    log.write("[%s] 端口已打开：%s（DTR=%s RTS=%s%s）\n"
              % (_stamp(), args.port, args.dtr, args.rts,
                 "，已复位" if args.reset_on_open else ""))

    buf = ""
    coredump_tail = b""
    coredump_skipped = False
    try:
        while not stop["flag"]:
            chunk = ser.read(4096)
            if chunk:
                if args.skip_coredump and not coredump_skipped:
                    scan = coredump_tail + chunk
                    if b"BFLB COREDUMP" in scan:
                        # coredump.c 每打印 1 KB 检查一次 UART；发 $ 让它跳过慢速
                        # UART 转储，随后由 backtrace_tasks_all_isr 打印所有任务栈。
                        ser.write(b"$")
                        coredump_skipped = True
                        log.write("[%s] >>> 发送 $：跳过 coredump，等待片上回溯\n" % _stamp())
                        log.flush()
                    coredump_tail = scan[-32:]
                text = chunk.decode("utf-8", "replace")
                for line in text.split("\n"):
                    if line.strip():
                        log.write("[%s] %s\n" % (_stamp(), line.rstrip()))
                log.flush()
            try:
                data = os.read(fd, 4096)
                if data:
                    buf += data.decode("utf-8", "replace")
                    while "\n" in buf:
                        cmd, buf = buf.split("\n", 1)
                        cmd = cmd.strip()
                        if cmd:
                            log.write("[%s] >>> 发送: %s\n" % (_stamp(), cmd))
                            log.flush()
                            # 先发一个空行唤醒 CLI：端口打开后的首个字节常被吞掉，
                            # 直接发命令会丢掉首字符（表现为"命令未找到"）
                            ser.write(b"\r\n")
                            time.sleep(0.25)
                            ser.reset_input_buffer()
                            ser.write((cmd + "\r\n").encode())
            except BlockingIOError:
                pass
            except OSError:
                break
            time.sleep(0.05)
    except KeyboardInterrupt:
        pass
    finally:
        log.write("[%s] === 会话结束 ===\n" % _stamp())
        log.close()
        ser.close()
    return 0


def cmd_reset(args):
    """脉冲复位线重启模组：本调试器的复位信号在 RTS 上（有效即保持复位）。"""
    import serial

    ser = serial.Serial(args.port, args.baud, timeout=0.2)
    ser.dtr = args.dtr
    ser.rts = False
    time.sleep(0.3)
    ser.rts = True          # 置位 RTS 触发复位
    time.sleep(args.hold)
    ser.rts = False         # 释放
    ser.dtr = args.dtr
    time.sleep(0.2)
    ser.close()
    print("已脉冲复位（RTS 保持 %.2f s）" % args.hold)
    return 0


def cmd_cycle(args):
    """取得一次全新的可用链路：重启热点并关联，供随后的实验直接使用。

    热点有无交互静置上限（120 s，页面请求会续期），而两次实验之间的等待也算静置，
    因此每次实验都从这里开始，避免读到过期状态。
    另：停止与启动之间必须留出间隔——紧接着开始时，上一个服务任务的收尾会把
    新起的信标立即关掉。
    """
    print("[1/3] 重启热点...")
    if not os.path.exists(args.fifo):
        print("串口会话未运行（FIFO 不存在）：%s" % args.fifo)
        return 1
    try:
        _fifo_send(args.fifo, "webprov stop")
    except OSError:
        print("串口会话未运行（FIFO 无读端）：请先启动 serial 子命令")
        return 1
    offset = _log_offset(args.log)

    # 等待退出真正完成：停止是异步的，紧接着启动会被上一个任务的收尾把新信标关掉
    t0 = time.time()
    while time.time() - t0 < args.stop_wait:
        time.sleep(1.0)
        if _log_has(args.log, '"state":"idle"', offset):
            break
    else:
        print("等待退出超时（%d s）：请检查 %s" % (args.stop_wait, args.log))
        return 2

    offset = _log_offset(args.log)
    _fifo_send(args.fifo, "webprov start")
    t0 = time.time()
    ok = False
    while time.time() - t0 < args.start_wait:
        time.sleep(1.0)
        # 以 AT 应答为准：SDK 侧的 "Starting AP" 行受调试开关门控，未必输出
        if _log_has(args.log, '"state":"ap_up"', offset):
            ok = True
            break
    if not ok:
        print("未在 %d s 内看到热点启动：请检查 %s" % (args.start_wait, args.log))
        return 2
    print("      热点已启动，等待信标稳定 %d s" % args.settle)
    time.sleep(args.settle)

    print("[2/3] 宿主机无线关联 %s..." % args.ssid)
    rc = cmd_join(args)
    if rc != 0:
        return rc
    print("[3/3] 链路就绪")
    return 0


def _fifo_send(fifo, command):
    """向串口会话注入命令；无读端时立即报错（FIFO 写会阻塞，不能干等）。"""
    fd = os.open(fifo, os.O_WRONLY | os.O_NONBLOCK)
    try:
        os.write(fd, (command + "\n").encode())
    finally:
        os.close(fd)


def _log_offset(path):
    """日志当前写入位置：用于只匹配本次操作之后的输出。"""
    try:
        return os.path.getsize(path)
    except OSError:
        return 0


def _log_has(path, needle, offset):
    try:
        with open(path, "rb") as f:
            f.seek(offset)
            return needle.encode("utf-8") in f.read()
    except OSError:
        return False


def cmd_at(args):
    if not os.path.exists(args.fifo):
        print("串口会话未运行：请先启动 serial 子命令（FIFO 不存在：%s）" % args.fifo)
        return 1
    with open(args.fifo, "w") as f:
        f.write(args.command + "\n")
    print("已注入：%s" % args.command)
    return 0


# ============================ 宿主机无线 ============================

def _run_win(cmd):
    """执行 Windows 侧命令（经 WSL 互操作），返回 (退出码, 合并输出)。

    工作目录固定为 /mnt/c：从 \\\\wsl$ 路径启动 cmd 会打印 UNC 不受支持告警，
    混进输出里影响解析。
    """
    try:
        p = subprocess.run(cmd, capture_output=True, timeout=60, cwd="/mnt/c")
    except FileNotFoundError:
        return 127, "找不到 Windows 命令 %s：本机可能不在 WSL 下运行" % cmd[0]
    except subprocess.TimeoutExpired:
        return 124, "命令超时：%s" % " ".join(cmd)
    out = _decode_win(p.stdout) + _decode_win(p.stderr)
    return p.returncode, out


def _decode_win(raw):
    """Windows 程序输出的编码随控制台代码页变化：优先按 UTF-8 解，失败再按 GBK。"""
    try:
        return raw.decode("utf-8")
    except UnicodeDecodeError:
        return raw.decode("gbk", "replace")


def _win_temp_dir():
    """返回 (WSL 路径, Windows 路径) 的临时目录：Windows 侧命令不认 WSL 路径。"""
    code, out = _run_win(["cmd.exe", "/c", "echo", "%USERNAME%"])
    lines = [ln.strip() for ln in out.splitlines() if ln.strip()]
    user = lines[-1] if code == 0 and lines else None
    if not user:
        # 兜底：取 C:\\Users 下唯一的非系统用户目录
        users = [d for d in os.listdir("/mnt/c/Users")
                 if d not in ("All Users", "Default", "Default User", "Public",
                              "desktop.ini") and not d.startswith("ADMINI~")]
        user = users[0] if users else "Public"
    sub_path = "AppData/Local/Temp"
    return ("/mnt/c/Users/%s/%s" % (user, sub_path),
            "C:\\Users\\%s\\%s" % (user, sub_path.replace("/", "\\")))


OPEN_PROFILE_XML = """<?xml version="1.0"?>
<WLANProfile xmlns="http://www.microsoft.com/networking/WLAN/profile/v1">
  <name>{ssid}</name>
  <SSIDConfig><SSID><name>{ssid}</name></SSID></SSIDConfig>
  <connectionType>ESS</connectionType>
  <connectionMode>manual</connectionMode>
  <MSM><security>
    <authEncryption>
      <authentication>open</authentication>
      <encryption>none</encryption>
      <useOneX>false</useOneX>
    </authEncryption>
  </security></MSM>
</WLANProfile>
"""


def cmd_join(args):
    """关联设备热点并确认链路可用。

    宿主机无线网卡在关联开放热点后可能静默丢链（不发 deauth、也没有 HTTP
    请求到达设备），因此"发起连接"不等于"链路可用"。此处以
    能否取到设备接口的响应作为判据，失败则断开重试。
    """
    tmpdir, win_tmpdir = _win_temp_dir()
    xml_path = os.path.join(tmpdir, "axk_open_profile.xml")
    win_xml = win_tmpdir + "\\axk_open_profile.xml"
    with open(xml_path, "w", newline="\r\n") as f:
        f.write(OPEN_PROFILE_XML.format(ssid=args.ssid))

    code, out = _run_win(["netsh.exe", "wlan", "add", "profile",
                          "filename=%s" % win_xml, "user=current"])
    if code != 0:
        print("添加配置文件失败：rc=%d\n%s" % (code, out.strip()))
        return 1

    probe = "http://%s/session" % args.device
    for attempt in range(1, args.retries + 1):
        _run_win(["netsh.exe", "wlan", "connect", "name=%s" % args.ssid,
                  "ssid=%s" % args.ssid])
        t0 = time.time()
        while time.time() - t0 < args.wait:
            time.sleep(1.5)
            code, body = _http(probe, "GET", None, 3.0)
            if code == 200:
                print("链路可用：%s（第 %d 次尝试，用时 %.1f s）"
                      % (args.device, attempt, time.time() - t0))
                return 0
        print("第 %d 次尝试未取得设备响应，断开后重试" % attempt)
        _run_win(["netsh.exe", "wlan", "disconnect"])
        time.sleep(3)

    print("连续 %d 次均未建立可用链路：请确认热点已启动（serial 会话执行 "
          "`webprov start`，并等待约 10 s 让信标稳定）" % args.retries)
    return 2


def cmd_leave(args):
    code, out = _run_win(["netsh.exe", "wlan", "disconnect"])
    print("断开无线：rc=%d\n%s" % (code, out.strip()))
    return code


def cmd_wifi(args):
    code, out = _run_win(["netsh.exe", "wlan", "show", "interfaces"])
    print(out.strip())
    return code


# ============================ 页面访问 ============================

def _device_reachable(device=DEFAULT_DEVICE, timeout=2.0):
    try:
        urllib.request.urlopen("http://%s/" % device, timeout=timeout)
        return True
    except urllib.error.HTTPError:
        return True       # 有 HTTP 响应即视为可达
    except Exception:
        return False


def _decode_body(resp, raw):
    if (resp.headers.get("Content-Encoding") or "").lower() == "gzip":
        raw = gzip.decompress(raw)
    return raw.decode("utf-8", "replace")


def _http(url, method, body, timeout):
    data = body.encode() if body else None
    req = urllib.request.Request(url, data=data, method=method)
    if data:
        req.add_header("Content-Type", "application/json")
    try:
        with urllib.request.urlopen(req, timeout=timeout) as resp:
            return resp.status, _decode_body(resp, resp.read())
    except urllib.error.HTTPError as e:
        return e.code, _decode_body(e, e.read())
    except Exception as e:
        return 0, "请求失败：%s" % e


def cmd_http(args):
    base = "http://%s" % args.device
    t0 = time.time()
    code, body = _http(base + args.path, args.method.upper(), args.body, args.timeout)
    dt = time.time() - t0
    print("--- %s %s%s ---" % (args.method.upper(), base, args.path))
    print("耗时：%.3f s   状态码：%s" % (dt, code if code else "无响应"))
    print("正文：\n%s" % body)
    return 0 if code else 2


# ============================ 入口 ============================

def main():
    p = argparse.ArgumentParser(
        description="网页配网闭环调试辅助（详见文件头注释）",
        formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = p.add_subparsers(dest="cmd", required=True)

    s = sub.add_parser("serial", help="常驻串口会话（日志落盘 + FIFO 注入）")
    s.add_argument("--port", default="/dev/ttyACM0")
    s.add_argument("--baud", type=int, default=115200)
    s.add_argument("--log", default="/tmp/axk_webprov.log")
    s.add_argument("--fifo", default=DEFAULT_FIFO)
    s.add_argument("--dtr", type=lambda v: v.lower() != "false", default=DEFAULT_DTR)
    s.add_argument("--rts", type=lambda v: v.lower() != "false", default=DEFAULT_RTS)
    s.add_argument("--reset-on-open", type=lambda v: v.lower() != "false", default=True,
                   help="打开端口后脉冲复位一次，保证应用运行（烧录后必须）")
    s.add_argument("--skip-coredump", type=lambda v: v.lower() != "false", default=False,
                   help="看到 BFLB COREDUMP 后自动发 $ 跳过慢速 UART 转储，让片上 backtrace 打印所有任务栈")
    s.set_defaults(func=cmd_serial)

    s = sub.add_parser("at", help="向串口会话注入一行 AT 命令")
    s.add_argument("command")
    s.add_argument("--fifo", default=DEFAULT_FIFO)
    s.set_defaults(func=cmd_at)

    s = sub.add_parser("reset", help="脉冲复位线重启模组（需先停止 serial 会话）")
    s.add_argument("--port", default="/dev/ttyACM0")
    s.add_argument("--baud", type=int, default=115200)
    s.add_argument("--hold", type=float, default=0.15, help="复位保持秒数")
    s.add_argument("--dtr", type=lambda v: v.lower() != "false", default=DEFAULT_DTR)
    s.set_defaults(func=cmd_reset)

    s = sub.add_parser("cycle", help="取得一次全新可用链路（重启热点 + 关联）")
    s.add_argument("ssid")
    s.add_argument("--fifo", default=DEFAULT_FIFO)
    s.add_argument("--log", default="/tmp/axk_webprov.log")
    s.add_argument("--device", default=DEFAULT_DEVICE)
    s.add_argument("--restart-gap", type=float, default=4.0, help="（保留）停止与启动之间的最小间隔")
    s.add_argument("--stop-wait", type=int, default=20, help="等待热点退出完成的秒数")
    s.add_argument("--start-wait", type=int, default=20, help="等待热点启动的秒数")
    s.add_argument("--settle", type=int, default=8, help="热点起来后等待信标稳定的秒数")
    s.add_argument("--wait", type=int, default=20, help="单次关联尝试等待的秒数")
    s.add_argument("--retries", type=int, default=3, help="关联尝试次数")
    s.set_defaults(func=cmd_cycle)

    s = sub.add_parser("join", help="宿主机无线关联设备热点（开放网络）")
    s.add_argument("ssid")
    s.add_argument("--device", default=DEFAULT_DEVICE)
    s.add_argument("--wait", type=int, default=20, help="单次尝试等待可用的秒数")
    s.add_argument("--retries", type=int, default=3, help="尝试次数")
    s.set_defaults(func=cmd_join)

    s = sub.add_parser("leave", help="断开宿主机无线连接")
    s.set_defaults(func=cmd_leave)

    s = sub.add_parser("wifi", help="查看宿主机无线接口状态")
    s.set_defaults(func=cmd_wifi)

    s = sub.add_parser("http", help="访问设备页面接口")
    s.add_argument("method", choices=["get", "post", "raw"])
    s.add_argument("path")
    s.add_argument("body", nargs="?")
    s.add_argument("--device", default=DEFAULT_DEVICE)
    s.add_argument("--timeout", type=float, default=10.0)
    s.set_defaults(func=cmd_http)

    args = p.parse_args()
    return args.func(args)


if __name__ == "__main__":
    sys.exit(main())
