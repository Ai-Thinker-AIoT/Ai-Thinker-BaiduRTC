#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""网页配网两网交替循环验证（BL616CL 测试台）。

每轮：确保设备配网热点在 → 宿主机连接设备热点 → 取会话 token → 提交目标
网络 → 轮询 /status 到 ok/fail → 记录。目标网络按传入顺序交替，用于验证
连续配网在多个网络之间切换时的稳定性。

前置：tools/webprov_loop.py serial 已在同一 LOG/FIFO 上常驻
（见 tools/README.md），宿主机无线可用，设备处于蓝牙/控制台可控状态。

用法：
    python3 tools/webprov_loop30.py --ap-ssid AiPi-PalChatV3-FB51 \\
        --net "TestAP-1:testpass123" --net "TestAP-2:testpass456" \\
        --log /tmp/wp30.log --fifo /tmp/wp30.fifo --rounds 30

结果逐行打印 JSON，同时写入 --result（默认 /tmp/wp30-rounds.json）。
"""
import argparse
import json
import os
import re
import subprocess
import sys
import time

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
LOOP = os.path.join(REPO, "tools", "webprov_loop.py")
DEV = "192.168.169.1"
FIFO = "/tmp/wp30.fifo"


def say(msg):
    print(f"[{time.strftime('%H:%M:%S')}] {msg}", flush=True)


def run_loop(args, timeout=120):
    return subprocess.run([sys.executable, LOOP, *args],
                          cwd=REPO, capture_output=True, text=True,
                          timeout=timeout)


def inject(line):
    return run_loop(["at", line, "--fifo", FIFO], timeout=30)


def http_json(method, path, body=None):
    args = ["http", method, path]
    if body is not None:
        args.append(json.dumps(body))
    r = run_loop(args, timeout=30)
    text = r.stdout or ""
    idx = text.find("{")
    if idx < 0:
        return None
    try:
        obj, _ = json.JSONDecoder().raw_decode(text[idx:])
        return obj
    except ValueError:
        return None


def join(ap_ssid):
    r = run_loop(["join", ap_ssid, "--wait", "20", "--retries", "2"], timeout=150)
    return "链路可用" in (r.stdout or "")


def leave():
    run_loop(["leave"], timeout=60)


def console_state(log_path, timeout=10):
    """注入 webprov status，只从注入点之后的日志新增部分取状态应答。

    不能回读日志尾部：设备建联/会话静默期间没有新日志，回读会把旧状态
    当成当前状态（上一版曾因此把 success 误判为 ap_up，去连一个不存在的热点）。
    """
    base = os.path.getsize(log_path)
    inject("webprov status")
    t0 = time.time()
    while time.time() - t0 < timeout:
        time.sleep(0.5)
        try:
            with open(log_path, "rb") as f:
                f.seek(base)
                data = f.read().decode("utf-8", "replace")
        except OSError:
            continue
        matches = list(re.finditer(
            r'\{"role":"AI board","msgType":"webprov".*?"status":"OK"\}',
            data, re.S))
        if matches:
            try:
                return json.loads(matches[-1].group()).get("data", {})
            except ValueError:
                pass
    return None


def wait_state(log_path, want, timeout, ap_ssid):
    """等设备进入指定 webprov 状态；idle 或读不到状态时重发 start。"""
    t0 = time.time()
    last_start = 0.0
    st = None
    while time.time() - t0 < timeout:
        st = console_state(log_path)
        state = (st or {}).get("state")
        if state in want:
            return st
        if state == "idle":
            inject("webprov start")
            last_start = time.time()
            time.sleep(6)
        elif state is None and time.time() - last_start > 8:
            # 会话静默期控制台可能不响应：隔一段时间重发，不能只发一次。
            inject("webprov start")
            last_start = time.time()
            time.sleep(4)
        else:
            time.sleep(2)
    return st


def one_round(log_path, fifo, ap_ssid, ssid, pwd, idx):
    say(f"--- 第 {idx} 轮：{ssid} ---")
    st = console_state(log_path)
    state = (st or {}).get("state")

    # 上一轮成功后的保持期：等热点收尾再重新起，避免提交被判忙。
    # 控制台把 SUCCESS 映射为 "ok"（与 /status 一致），不是 "success"。
    if state == "ok":
        say("  上一轮成功保持中，等热点收尾")
        t0 = time.time()
        while time.time() - t0 < 25:
            st = console_state(log_path)
            if (st or {}).get("state") == "idle":
                break
            time.sleep(2)
        state = (st or {}).get("state")

    if state == "idle" or state is None:
        inject("webprov start")
        time.sleep(6)
        st = wait_state(log_path, {"ap_up", "fail"}, 40, ap_ssid)
        state = (st or {}).get("state")
    if state not in ("ap_up", "fail"):
        say(f"  热点未就绪（state={state}）")
        return "no_ap"

    # 宿主机连设备热点后提交。
    leave()
    time.sleep(2)
    if not join(ap_ssid):
        say("  宿主机未能加入热点")
        return "no_link"

    tok = ""
    sess = http_json("get", "/session")
    if isinstance(sess, dict):
        tok = sess.get("t", "")

    log_base = os.path.getsize(log_path)
    resp = http_json("post", "/submit", {"ssid": ssid, "pwd": pwd, "token": tok})
    if not resp or not resp.get("ok"):
        # 设备“正在处理上一次提交”时退避重试。
        for _ in range(4):
            reason = str((resp or {}).get("reason", ""))
            if "上一次提交" not in reason:
                break
            time.sleep(3)
            resp = http_json("post", "/submit",
                             {"ssid": ssid, "pwd": pwd, "token": tok})
        if not resp or not resp.get("ok"):
            say(f"  提交被拒：{resp}")
            return "submit_rejected"

    t0, outcome = time.time(), "unknown"
    last_console = 0.0
    while time.time() - t0 < 60:
        st = http_json("get", "/status")
        if isinstance(st, dict) and st.get("state") in ("ok", "fail"):
            outcome = st["state"]
            break
        # 跨信道时设备先停 AP 再连目标网络，宿主链路随即断开；成功后状态机
        # 直接收尾为 idle，HTTP 和状态查询都读不到 "ok"。以串口日志为准：
        # keep existing link / restore saved network 表示已连上目标网络，
        # connect ... failed 表示本轮失败。
        try:
            with open(log_path, "rb") as f:
                f.seek(log_base)
                new_log = f.read().decode("utf-8", "replace")
        except OSError:
            new_log = ""
        if (f"keep existing link '{ssid}'" in new_log or
                f"restore saved network '{ssid}'" in new_log):
            outcome = "ok"
            break
        if f"connect '{ssid}' failed" in new_log:
            outcome = "fail"
            break
        # 串口控制台兜底（同信道失败/成功保持期）。
        if time.time() - last_console > 6:
            cst = console_state(log_path)
            cs = (cst or {}).get("state")
            if cs in ("ok", "fail"):
                outcome = cs
                break
            last_console = time.time()
        time.sleep(1.5)
    say(f"  结果：{outcome}")
    leave()
    time.sleep(1)
    return outcome


def main():
    p = argparse.ArgumentParser(description="网页配网两网交替循环验证")
    p.add_argument("--ap-ssid", required=True, help="设备配网热点名")
    p.add_argument("--net", action="append", required=True,
                   help="目标网络，格式 SSID:口令（可重复，按顺序交替）")
    p.add_argument("--log", default="/tmp/wp30.log", help="串口会话日志")
    p.add_argument("--fifo", default="/tmp/wp30.fifo", help="串口会话 FIFO")
    p.add_argument("--rounds", type=int, default=30)
    p.add_argument("--result", default="/tmp/wp30-rounds.json")
    a = p.parse_args()

    global FIFO
    FIFO = a.fifo

    nets = []
    for item in a.net:
        ssid, _, pwd = item.partition(":")
        if not ssid:
            say(f"网络参数无效：{item}")
            return 2
        nets.append((ssid, pwd))
    if len(nets) < 2:
        say("至少传两个 --net 才能交替")
        return 2
    if not os.path.exists(a.log):
        say(f"串口日志不存在：{a.log}；先启动 webprov_loop.py serial")
        return 2

    rows = []
    for i in range(1, a.rounds + 1):
        ssid, pwd = nets[(i - 1) % len(nets)]
        try:
            outcome = one_round(a.log, a.fifo, a.ap_ssid, ssid, pwd, i)
        except subprocess.TimeoutExpired as exc:
            outcome = f"timeout:{exc.cmd[-1] if exc.cmd else ''}"
            say(f"  轮次超时：{exc}")
        except Exception as exc:  # noqa: BLE001
            outcome = f"exception:{type(exc).__name__}"
            say(f"  轮次异常：{exc}")
        rows.append({"round": i, "ssid": ssid, "outcome": outcome})
        with open(a.result, "w", encoding="utf-8") as f:
            json.dump(rows, f, ensure_ascii=False, indent=2)

    ok = sum(1 for r in rows if r["outcome"] == "ok")
    fail = sum(1 for r in rows if r["outcome"] == "fail")
    other = len(rows) - ok - fail
    say(f"===== 汇总：{len(rows)} 轮｜成功 {ok}｜失败 {fail}｜其他 {other} =====")
    say(json.dumps(rows, ensure_ascii=False))
    return 0 if ok == len(rows) else 1


if __name__ == "__main__":
    sys.exit(main())
