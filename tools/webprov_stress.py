#!/usr/bin/env python3
"""配网崩溃复现：AP 被客户端持续访问时，反复提交"关联会成功"的目标网络。

复现对象：
设备起软 AP（开放 + DHCP 服务端），一台终端连上后持续访问（DNS/HTTP），
此时提交目标网络让设备去关联——崩溃发生在"关联成功、开始取地址"那一瞬。

本脚本用**关联必然成功**的目标（环境中开放的网络，或已知口令的网络）让每一轮都走到
该时刻；并用一个常驻后台线程持续发 DNS/HTTP，模拟终端的后台流量。

崩溃判据取自串口日志中的 `exception_entry`（断言触发后进入异常处理）。崩溃后设备会
复位，脚本等待其回到可服务状态再继续，并把每次崩溃的上下文片段单独留存。

**副作用（重要）**：目标网络关联成功并取到地址后，设备会把它写入存储，
覆盖原有 Wi-Fi 配置。**建议目标就填设备当前所在的网络**（凭据写回同一份，无覆盖）；
若填别的网络，请在实验前记录当前凭据，实验后再提交一次原网络凭据还原。
凭据以明文存于 EasyFlash，可用
`BLFlashCommand-ubuntu --chip bl616cl --read --flash --start <地址> --len <长度> \
--port /dev/ttyACM0 --file <转储>` 读回。

用法：
    python3 tools/webprov_stress.py --ssid <目标网络名> [--pwd <口令>] \\
        --port /dev/ttyACM0 --log /tmp/wp.log --fifo /tmp/wp.fifo --rounds 40

前置：`tools/webprov_loop.py serial` 已在同一 FIFO/日志上常驻（见 tools/README.md）。
"""
import argparse
import json
import os
import re
import socket
import subprocess
import sys
import threading
import time
import urllib.request

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def say(msg):
    print(f"[{time.strftime('%H:%M:%S')}] {msg}", flush=True)


def preflight(port, log):
    """开工前的硬检查。这三条来自现场踩坑经验：

    1) 同一串口被两个进程读时，pyserial 会抛 'multiple access on port'，
       先开的那个读到的字节会残缺，日志片段于是不可信；
    2) 两个批次同时驱动一台设备会互相抢会话，观察到的状态是两方混合的结果；
    3) 串口会话死后，向 FIFO 注入会一直阻塞，命令看似"发出去了"其实没到设备。
    """
    lock = f"/tmp/axk_stress_{os.path.basename(port)}.lock"
    if os.path.exists(lock):
        try:
            pid = int(open(lock).read().strip())
            os.kill(pid, 0)
            return f"已有一个批次在跑（PID {pid}）——两个批次同时驱动设备会互相抢会话，已中止"
        except (ValueError, ProcessLookupError, PermissionError):
            pass
    open(lock, "w").write(str(os.getpid()))

    try:
        out = subprocess.run(["fuser", port], capture_output=True, text=True, timeout=10)
        holders = [int(x) for x in out.stdout.split() if x.strip().isdigit()]
    except Exception:
        holders = []
    if len(holders) > 1:
        return (f"{port} 被 {len(holders)} 个进程同时持有 {holders}——"
                f"读端不止一个时日志会残缺，先只留一个读端再跑")

    if not os.path.exists(log):
        return f"日志 {log} 不存在：请先起串口会话（tools/webprov_loop.py serial）"
    n0 = os.path.getsize(log)
    time.sleep(5)
    if os.path.getsize(log) == n0:
        say(f"  （提示：{log} 5 秒内无增长；设备空闲时正常，但请确认串口会话确实活着）")
    return None


class Harness:
    def __init__(self, a):
        self.a = a
        self.dev = a.device
        self.fifo = a.fifo
        self.log = a.log

    # ---------- 串口会话 ----------
    def console(self, cmd, expect_log=False):
        """注入控制台命令；expect_log 时要求日志随后增长，用于识别串口会话卡死。"""
        n0 = os.path.getsize(self.log) if os.path.exists(self.log) else 0
        subprocess.run([sys.executable, os.path.join(REPO, "tools/webprov_loop.py"),
                        "at", cmd, "--fifo", self.fifo],
                       cwd=REPO, capture_output=True, text=True, timeout=30)
        if not expect_log:
            return True
        t0 = time.time()
        while time.time() - t0 < self.a.log_wait:
            if os.path.exists(self.log) and os.path.getsize(self.log) > n0:
                return True
            time.sleep(0.5)
        return False

    def log_bytes(self):
        with open(self.log, "rb") as f:
            return f.read()

    def log_count(self, pat):
        return self.log_bytes().count(pat)

    def crash_seen(self):
        return self.log_count(b"exception_entry") > 0

    def wait_log(self, pat, timeout_s, since=None):
        base = self.log_count(pat) if since is None else since
        t0 = time.time()
        while time.time() - t0 < timeout_s:
            if self.crash_seen():
                return "CRASH"
            if self.log_count(pat) > base:
                return "OK"
            time.sleep(0.5)
        return None

    def keep_crash_context(self, tag):
        """把最近一次崩溃前后的日志片段单独留存，供事后分析。"""
        data = self.log_bytes().decode("utf-8", "replace").splitlines()
        idx = [i for i, l in enumerate(data) if "exception_entry" in l]
        if not idx:
            return None
        i = idx[-1]
        seg = data[max(0, i - 40): i + 12]
        path = f"/tmp/axk_crash_{tag}.txt"
        with open(path, "w", encoding="utf-8") as f:
            f.write("\n".join(seg) + "\n")
        return path

    def wait_reboot(self, timeout_s=90):
        """崩溃后设备会复位：等它重新可用（控制台有响应）再继续下一轮。"""
        t0 = time.time()
        while time.time() - t0 < timeout_s:
            time.sleep(5)
            if self.console("webprov status", expect_log=True):
                return True
        return False

    def console_state(self):
        """用控制台读状态：热点不在或页面不可达时也能读。"""
        n0 = len(self.log_bytes())
        if not self.console("webprov status"):
            return None
        time.sleep(2.5)
        d = self.log_bytes()[n0:].decode("utf-8", "replace")
        m = re.search(r'\{"role":"AI board","msgType":"webprov".*?"status":"OK"\}', d, re.S)
        if not m:
            return None
        try:
            return json.loads(m.group()).get("data", {})
        except Exception:
            return None

    def ap_up_from_log(self):
        """日志判据：最后一次 AP-ENABLED 晚于最后一次 AP-DISABLED，即热点在。"""
        b = self.log_bytes()
        en = b.rfind(b"AP-ENABLED")
        dis = b.rfind(b"AP-DISABLED")
        return en != -1 and en > dis

    def ensure_ap(self):
        """确保热点在且稳定：热点在就复用，不在才启动。

        `stop` 后紧接 `start` 时，上一会话的 HTTP 控制块可能以本地端口 80 留在
        TIME-WAIT（约 120 秒），新会话 bind 被拒后服务任务收尾并关掉热点。
        该缺陷已修，start 紧跟收尾可成功，故等待 3 秒。
        """
        for attempt in range(1, 4):
            # 判据取自日志而非控制台：AP-ENABLED / AP-DISABLED 是设备每次起停都打印的，
            # 而控制台应答偶尔慢，用它判"没起来"会误判。
            if self.ap_up_from_log():
                time.sleep(5)
                if self.ap_up_from_log():
                    return "OK"
                say("  上一轮会话已收尾（热点拆了），重新起热点")
            time.sleep(3)
            n0 = self.log_count(b'"state":"ap_up"')
            self.console("webprov start")
            r = self.wait_log(b'"state":"ap_up"', 35, since=n0)
            if r == "CRASH":
                return "CRASH"
            time.sleep(6)
        return None

    def wait_not_connecting(self, timeout_s=45):
        """上一轮的接入若还在进行，先等它出结果，否则提交会被判忙。"""
        t0 = time.time()
        while time.time() - t0 < timeout_s:
            if self.crash_seen():
                return "CRASH"
            st = self.console_state()
            if st and st.get("state") != "connecting":
                return "OK"
            time.sleep(4)
        return None

    # ---------- 设备接口 ----------
    def get(self, path, timeout=8):
        with urllib.request.urlopen(f"http://{self.dev}{path}", timeout=timeout) as r:
            return json.loads(r.read().decode())

    def post(self, path, obj, timeout=8):
        req = urllib.request.Request(f"http://{self.dev}{path}",
                                     data=json.dumps(obj).encode(),
                                     headers={"Content-Type": "application/json"},
                                     method="POST")
        with urllib.request.urlopen(req, timeout=timeout) as r:
            return json.loads(r.read().decode())

    def join(self):
        # 单次调用内的重试不宜过多：入网失败往往因为热点已被自己收尾，
        # 较长的一次调用会跨过热点寿命，交给外层"先确认热点再入网"的循环更划算。
        r = subprocess.run([sys.executable, os.path.join(REPO, "tools/webprov_loop.py"),
                            "join", self.a.ap_ssid, "--wait", "20", "--retries", "2"],
                           cwd=REPO, capture_output=True, text=True, timeout=120)
        return "链路可用" in r.stdout

    def leave(self):
        subprocess.run([sys.executable, os.path.join(REPO, "tools/webprov_loop.py"), "leave"],
                       cwd=REPO, capture_output=True, text=True, timeout=60)


class Load(threading.Thread):
    """常驻后台线程：模拟终端的后台流量（DNS 查询 + 探测型 HTTP）。"""

    def __init__(self, dev, interval=1.0):
        super().__init__(daemon=True)
        self.dev = dev
        self.interval = interval
        self.stop_flag = False
        self.n_dns = self.n_http = 0
        self.domains = ["connectivitycheck.gstatic.com", "www.msftconnecttest.com",
                        "captive.apple.com"]

    def run(self):
        s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        s.settimeout(0.4)
        i = 0
        while not self.stop_flag:
            name = self.domains[i % len(self.domains)]
            i += 1
            q = b"\x12\x34\x01\x00\x00\x01\x00\x00\x00\x00\x00\x00"
            for lab in name.split("."):
                q += bytes([len(lab)]) + lab.encode()
            q += b"\x00\x00\x01\x00\x01"
            try:
                s.sendto(q, (self.dev, 53))
                s.recvfrom(512)
                self.n_dns += 1
            except Exception:
                pass
            if i % 3 == 0:
                try:
                    with urllib.request.urlopen(f"http://{self.dev}/generate_204",
                                                timeout=3) as r:
                        r.read()
                    self.n_http += 1
                except Exception:
                    pass
            time.sleep(self.interval)
        s.close()


def one_round(h, load, idx, rows):
    say(f"--- 第 {idx} 轮 ---")
    if not h.console("webprov status", expect_log=True):
        return "serial_dead"
    ap0 = h.log_count(b"AP-ENABLED")
    r = h.ensure_ap()
    if r == "CRASH":
        return "CRASH"
    if r is None:
        say("  热点未能稳定起来，本轮作废")
        return "no_ap"
    r = h.wait_not_connecting()
    if r == "CRASH":
        return "CRASH"
    if r is None:
        say("  上一轮接入一直没出结果，本轮作废")
        return "stuck"
    # 宿主入网：先断开残留，再等信标稳定（热点每轮可能换信道）。
    # 同一轮内多试几次：热点已经起来了，因入网失败就整轮作废等于白等一次热点启动。
    h.leave()
    time.sleep(8)
    joined = False
    for attempt in range(1, h.a.join_attempts + 1):
        # 准入网前先确认热点还在：热点无终端访问时会自己收尾（静置上限 120 秒），
        # 一次入网重试就可能跨过这个窗口；对着已消失的热点重试是纯浪费。
        r = h.ensure_ap()
        if r == "CRASH":
            return "CRASH"
        if h.join():
            joined = True
            break
        say(f"  第 {attempt} 次入网失败")
        h.leave()
        time.sleep(6)
    if not joined:
        say("  宿主机未能加入热点，本轮作废")
        return "no_link"
    time.sleep(2)
    # 提交（设备"正在处理上一次提交"时退避重试）
    tok = ""
    try:
        tok = h.get("/session").get("t", "")
    except Exception:
        pass
    tx0 = h.log_count(b"fhost_tx_req fail")
    for attempt in range(4):
        try:
            resp = h.post("/submit", {"ssid": h.a.ssid, "pwd": h.a.pwd, "token": tok})
        except Exception as e:
            say(f"  提交异常（设备可能已崩）：{type(e).__name__}")
            resp = None
        if resp and resp.get("ok"):
            say(f"  提交成功")
            break
        if resp and "上一次提交" in str(resp.get("reason", "")):
            time.sleep(3)
            continue
        say(f"  提交被拒：{resp}")
        break
    # 观察结果
    t0, outcome = time.time(), "unknown"
    while time.time() - t0 < h.a.round_timeout:
        if h.crash_seen():
            outcome = "CRASH"
            break
        try:
            st = h.get("/status", timeout=2)
        except Exception:
            time.sleep(0.3)
            continue
        if st.get("state") in ("ok", "fail"):
            outcome = st.get("state")
            break
        time.sleep(h.a.poll_interval)
    say(f"  结果：{outcome}  DNS={load.n_dns} HTTP={load.n_http}  "
        f"tx_req_fail +{h.log_count(b'fhost_tx_req fail') - tx0}")
    rows.append({"round": idx, "outcome": outcome,
                 "ap_starts": h.log_count(b"AP-ENABLED") - ap0})
    return outcome


def main():
    p = argparse.ArgumentParser(description="配网崩溃复现（见文件头说明与副作用提示）")
    p.add_argument("--ssid", required=True, help="目标网络名（关联必须能成功；建议填设备当前所在网络）")
    p.add_argument("--pwd", default="", help="目标网络口令；开放网络留空")
    p.add_argument("--ap-ssid", required=True, help="设备热点名（宿主机据此关联）")
    p.add_argument("--device", default="192.168.169.1", help="设备在热点内的地址")
    p.add_argument("--port", default="/dev/ttyACM0")
    p.add_argument("--log", default="/tmp/axk_stress.log")
    p.add_argument("--fifo", default="/tmp/axk_stress.fifo")
    p.add_argument("--rounds", type=int, default=10)
    p.add_argument("--round-timeout", type=int, default=45, help="单轮观察接入结果的秒数")
    p.add_argument("--poll-interval", type=float, default=1.0,
                   help="观察阶段轮询 /status 的周期（秒）；终端约 1 次/秒，不要设太小")
    p.add_argument("--load-interval", type=float, default=1.0,
                   help="后台模拟终端流量的周期（秒）；终端约 1 次/秒")
    p.add_argument("--join-attempts", type=int, default=3,
                   help="同一轮内宿主机入网的尝试次数；热点已起，多试几次比整轮作废划算")
    p.add_argument("--log-wait", type=int, default=12, help="注入后等待日志增长的秒数（判会话存活）")
    a = p.parse_args()

    problem = preflight(a.port, a.log)
    if problem:
        say(f"预检未通过：{problem}")
        return 2
    h = Harness(a)
    load = Load(a.device, a.load_interval)
    load.start()
    say(f"负载：DNS 每 {a.load_interval}s 一次、HTTP 每 3 次一次；"
        f"观察期 /status 每 {a.poll_interval}s 一次（与手机同量级）")
    rows, crashes, tag = [], 0, time.strftime("%m%d-%H%M")
    for i in range(1, a.rounds + 1):
        try:
            o = one_round(h, load, i, rows)
        except Exception as e:
            say(f"  轮次异常：{type(e).__name__}: {e}")
            o = "exception"
        if o == "serial_dead":
            say("串口会话卡死，批次中止（按 tools/README.md 第 5 条重挂 USB 后重跑）")
            break
        if o == "CRASH":
            crashes += 1
            path = h.keep_crash_context(f"{tag}-r{i}")
            say(f"!! 第 {i} 轮捕获崩溃，上下文留存于 {path}")
            if not h.wait_reboot():
                say("设备未在 90 秒内恢复，批次中止")
                break
            say("设备已恢复，继续下一轮")
        time.sleep(3)

    ok = sum(1 for r in rows if r["outcome"] == "ok")
    fail = sum(1 for r in rows if r["outcome"] == "fail")
    aps = sum(r.get("ap_starts", 0) for r in rows)
    say(f"===== 汇总：有效 {len(rows)} 轮｜关联成功 {ok}｜失败 {fail}｜崩溃 {crashes}｜"
        f"热点启动 {aps} 次 =====")
    say(json.dumps(rows, ensure_ascii=False))
    say('提示：崩溃率按"关联成功"的轮次数算；同一崩溃类型的样本需 ≥10 次才有比较意义')
    try:
        os.remove(f"/tmp/axk_stress_{os.path.basename(a.port)}.lock")
    except OSError:
        pass


if __name__ == "__main__":
    main()
