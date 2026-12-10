# tools/ — 工程工具

- `check-arch.sh` — 架构与配置纪律自检：
  - 分层 include 检查：`app/`、`modules/`、`features/` 禁止 include
    芯片业务 SDK 头（平台中间件白名单放行）
  - 芯片资源档案存在性：`chips/<chip>/config/axk_resource_cfg.h` 必须存在
  - `core/` 芯片配置头白名单：只允许包含 `axk_resource_cfg.h`
  - 取值定义点唯一：`.c` 中不得重复定义 `core/api/axk_config.h` 的宏；资源/策略类宏
    也不得写在 `.c` 中（须定义在 `axk_config.h`，以便由芯片档案覆写）
  - ABI 符号检查：`--elf <firmware.elf>` 时核对预编译库要求的关键符号完整解析

  ELF 产物位于芯片构建输出目录（BL602 示例）：

  ```sh
  # 分层与配置纪律检查
  tools/check-arch.sh

  # 追加 ABI 符号核对
  tools/check-arch.sh --elf chips/bl602/build/build_out/axk.elf
  ```

- `macro-dump.sh` — 芯片参数对照：用主机 gcc 只做预处理，导出两颗芯片各自
  生效的 `AXK_*` 取值并比对。要求两颗芯片取值一致时，用严格模式作为验收门槛：

  ```sh
  tools/macro-dump.sh                       # 打印取值差异
  tools/macro-dump.sh --expect-identical    # 存在差异即非零退出
  ```

- `bin-compare.sh` — 固件产物比对：排除构建时刻串后比较两份产物，用于验证
  "某次改动没有改变行为"（比只看尺寸严格）。镜像内嵌的构建时刻串来自两处，
  每次构建都会变化，故不能用逐字节比对：

  1. SDK 版本横幅 `Build:HH:MM:SS, Mon DD YYYY`；
  2. 源码 `__DATE__` / `__TIME__` 形成的字面量（本工程用于启动横幅与版本信息）。

  脚本按上述模式排除差异段，并逐类打印排除段数与位置，便于核对没有被误排除的内容
  （若某处真正的改动落在这些模式上，输出会显示排除段数增加，需人工确认）：

  ```sh
  tools/bin-compare.sh <基准固件> <待比较固件>
  ```

  注意：若改动后未重新编译引用了 `__DATE__`/`__TIME__` 的文件（如 `app_main.c`），
  两份产物的差异会恰好为 0，此时"完全相同"是平凡结论；要验证注释/文档类改动，
  应先 `touch` 相关源文件或全量重建。

- `ram-budget.sh` — 资源占用报告与余量红线：显示两颗芯片的静态占用（data+bss）、
  可用 RAM（链接脚本中供应用使用的区域之和）与剩余，并与 `tools/ram-baseline.txt`
  中的下限比较；低于下限时默认只提示。用于让"某芯片的缓冲调整挤占了多少余量"
  在构建后可见：

  ```sh
  tools/ram-budget.sh            # 报告，低于下限提示
  tools/ram-budget.sh --strict   # 低于下限以非零退出（提交前/CI）
  tools/ram-budget.sh --update   # 以当前测量值刷新基线
  ```

- `ota-pack.sh` — 仅 BL602 的 OTA 打包（由 `make CHIP=bl602 ota` 调用）：
  release 整包 + OTA 测试包生成、`ai_pack_head` 注入、MD5 与版本元数据、
  git tag。预览不构建：`make ota-preview`。BL616CL 用 `616cl-ota` / `7014-ota`。

- `serial_capture.py` — 串口日志抓取与硬件复位（调试辅助）：
  将串口输出抓取到本地文件，支持抓取前以 DTR/RTS 脉冲复位模组，
  用于启动、配网与连接流程的自动化验证。

  ```sh
  python3 tools/serial_capture.py --port /dev/ttyACM0 --duration 60 \
      --out /tmp/boot.log
  python3 tools/serial_capture.py --port /dev/ttyACM0 --rts-reset \
      --duration 90 --out /tmp/reboot.log
  ```

  选项 `--rts-reset` / `--dtr-reset` 按板接线选择复位信号，
  `--duration 0` 表示持续抓取直至手动终止。

- `webprov_loop.py` — 网页配网闭环调试辅助（串口会话、AT 注入、关联设备热点、访问设备页面）：

  ```sh
  # 常驻串口会话（日志落盘，命令经 FIFO 注入）
  python3 tools/webprov_loop.py serial --port /dev/ttyACM0 --log /tmp/wp.log --fifo /tmp/wp.fifo
  python3 tools/webprov_loop.py at "webprov start" --fifo /tmp/wp.fifo

  # 取得一次全新可用链路（重启热点 + 宿主机无线关联），先于每次实验执行
  python3 tools/webprov_loop.py cycle AiPi-082F --log /tmp/wp.log --fifo /tmp/wp.fifo

  # 访问设备页面接口
  python3 tools/webprov_loop.py http get /status
  ```

  运行约束（更换开发机或接线后需重新确认）：

  1. 开发机若无无线网卡（如在 WSL 中），需由宿主机无线网卡关联设备热点，
     再从 WSL 经宿主机路由访问 `192.168.169.1`；宿主机保留一条有线链路用于上网。
  2. 调试器控制线与模组启动脚相通，本机所用调试器的极性为**反相**：
     DTR 置位 + RTS 释放才有日志。`serial` 子命令的默认值按此设置。
  3. 烧录后模组停在下载等待态，仅摆控制线不足以上电启动应用，
     需一次复位脉冲——`serial` 默认打开端口后复位一次。
  4. 设备启动流程期间下发的 AT 命令会被丢弃，需重发；
     页面有无交互静置上限（默认 120 s），页面请求会续期，两次实验之间也会计时。
  5. **结束串口会话要让它正常退出**（发送终止信号），直接强杀会把 USB/IP 端点留在
     坏状态，之后打开该串口会阻塞；此时用 `usbipd detach` / `usbipd attach --wsl`
     重新挂载设备，设备节点编号会变化。
  6. 高频轮询设备页面时控制台日志会丢行（串口带宽有限），
     需要完整日志时降低轮询频率。

- `webprov_stress.py` — 配网压力复现（反复提交可关联的目标网络）：

  每轮确保热点在线并重新关联宿主机 → 持续发送 DNS/HTTP → 提交目标网络，
  用于观察协议栈异常。用法：

  ```sh
  # 目标用环境中开放的网络（关联会成功）
  python3 tools/webprov_stress.py --ssid Clock-Mini-3FFF \
      --ap-ssid AiPi-PalChatV3-XXXX --rounds 10 \
      --log /tmp/wp.log --fifo /tmp/wp.fifo
  ```

  注意：

  1. 目标网络关联成功后会写入并覆盖原有 Wi-Fi 配置，脚本不还原。实验前记录现有
     凭据，结束后提交一次原网络还原；直接使用设备当前网络可避免覆盖。
  2. 统计按“关联成功”的轮次计算，样本建议不少于 10 轮；目标口令错误时关联不会
     成功，不会进入目标路径。
  3. 批次开始前会检查串口会话是否存活；会话卡死时后续轮次会对着旧会话输出假数据，
     应中止并重新挂载串口。
  4. 每轮先 `leave` 再等待 8 秒入网；入网前确认热点仍存在（无终端访问时 120 秒后
     自动收尾）。
  5. 串口只允许一个读端；跑批次前关闭串口监视器，避免日志残缺。两个批次不要同时
     驱动同一台设备，预检用锁文件拦截第二个实例。
  6. 轮询与负载间隔保持默认 1 秒；不要用更高频率叠加 DNS/HTTP 洪水，压出的现象
     不代表正常使用场景。
  7. `serial` 子命令以 `w` 打开 `--log`，重挂会话会覆盖旧日志；需要保留时先复制。

- `webprov_loop30.py` — 网页配网两网交替循环验证（连续配网稳定性）：

  每轮确保配网热点在线 → 宿主机连接设备热点 → 取会话口令 → 提交目标网络，
  轮询 `/status` 到 `ok`/`fail`；目标网络按 `--net` 顺序交替。跨信道轮次设备
  先停 AP 再连 STA，成功后状态机直接收尾为 `idle`，结果以串口日志中的
  `keep existing link` / `connect ... failed` 兜底判定。

  ```sh
  # 先起常驻串口会话（同上）
  python3 tools/webprov_loop30.py --ap-ssid AiPi-PalChatV3-XXXX \
      --net "TestAP-1:testpass123" --net "TestAP-2:testpass456" \
      --rounds 30 --log /tmp/wp.log --fifo /tmp/wp.fifo \
      --result /tmp/wp30-rounds.json
  ```

  约束与 `webprov_stress.py` 相同（串口单读端、宿主无线关联、页面静置上限）；
  每轮成功后会覆盖设备已存 Wi-Fi 凭据，最后一轮结束设备停留在最后一个目标网络。

## 其它脚本

- `make_7014_ota.py` — 7014 OTA 包生成/校验（`7014-ota`、`check-7014-ota` 调用）。
- `make_616cl_ota.py` — 616CL 联网 OTA 包生成（`616cl-ota` 调用）。
- `check_ptable.py` / `flash_616cl_post.py` — 616CL 分区表回读与烧录后校验。
- `check_flash_budget.py` — Flash 预算检查。
- `at_test.py` / `axk_7014_workflow.py` / `gen_webprov_page.py` /
  `mcp_mcu_daemon.py` / `mcp_mcu_sim.py` — 调试与辅助脚本。

## 公开前注释扫描

`check_public_comments.py` 只输出命中的候选行，不要求人工通读全仓。默认扫描公开
导出范围；`--strict` 在 BLOCK 命中时返回非零。

```sh
python3 tools/check_public_comments.py --strict
python3 tools/check_public_comments.py --scope all
python3 tools/check_public_comments.py --changed   # 只扫当前改动
```

规则分两级：BLOCK 包括时间戳、内部编号、私有文档路径、内部 URL、个人邮箱、测试
账号和调试前缀；REVIEW 包括测量类措辞、对内叙事和待办标记。允许项写在
`tools/public-comment-allowlist.txt`，只放已确认可公开的第三方署名或协议字段。

