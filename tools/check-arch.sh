#!/usr/bin/env bash
#
# 架构自检：分层 include 纪律 + ABI 符号完整性
#
# 检查项：
#   1. app/ modules/ features/ 禁止 include 芯片业务 SDK 头
#      （中间件白名单：RTOS / CLI / cJSON / easyflash / opus / 标准 C）
#   2. 芯片资源档案存在性：chips/<chip>/config/axk_resource_cfg.h 必须存在
#   3. core/ 的芯片配置头白名单：只允许包含 axk_resource_cfg.h
#   4. 取值定义点唯一：.c 中不得重复定义 core/api/axk_config.h 的宏，
#      资源/策略类宏也不得写在 .c 中（须定义在 axk_config.h，可由芯片档案覆写）
#   5. （可选）给定 ELF 时核对预编译库要求的 ABI 符号均已解析
#
# 用法：
#   tools/check-arch.sh                            # 只做分层检查
#   tools/check-arch.sh --elf <axk.elf>            # 追加 ABI 符号核对（默认按 bl602 清单）
#   tools/check-arch.sh --chip bl616cl --elf <elf> # 按指定芯片的 ABI 清单核对
#
# ABI 核对所需的 nm 自动解析（显式 $NM > PATH 中的交叉 nm > 芯片工具链自带 > 系统 nm）；
# 工具缺失或无法解析 ELF 时给出明确提示，不会被误报为"符号缺失"。

set -u

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$REPO_ROOT"

ELF=""
CHIP="bl602"
while [ $# -gt 0 ]; do
    case "$1" in
        --elf)  ELF="${2:-}"; shift 2 ;;
        --chip) CHIP="${2:-}"; shift 2 ;;
        *) shift ;;
    esac
done
FAIL=0
SKIP=0

# ---------- 1) 分层 include 检查 ----------
# 角括号 include 白名单（平台中间件 / 标准 C / 组件公开头）
# 网络套接字头（sys/socket.h、arpa/inet.h）与 RTOS 头同属平台中间件：
# 两块芯片均由各自的协议栈实现层提供，属允许的例外。
# errno.h 属标准 C（套接字失败时打印原因用），与 stdio/stdlib 同类；不含任何芯片 SDK 依赖。
MIDDLEWARE_OK='^(FreeRTOS|task\.h|semphr\.h|timers\.h|queue\.h|portable\.h|cli\.h|cJSON\.h|easyflash\.h|mbedtls/|opus/|sys/socket\.h|arpa/inet\.h|netinet/in\.h|unistd\.h|sys/select\.h|stdio\.h|stdlib\.h|string\.h|stdint\.h|stdbool\.h|stddef\.h|stdarg\.h|inttypes\.h|limits\.h|math\.h|ctype\.h|errno\.h)'
# 禁止的芯片业务 SDK 头（含引号形式）
FORBIDDEN='[<"](wifi_mgmr|hal_wifi|bl_wifi|bl_uart|bl_sys|bl_gpio|bl602_|bl616cl_|bl616_|hosal|bflb|yloop|vfs|blog)'

FAIL_BEFORE=$FAIL
for dir in app modules features; do
    [ -d "$dir" ] || continue
    while IFS= read -r f; do
        while IFS=: read -r line rest; do
            # 角括号 include：必须命中中间件白名单（仓库内部头文件一律使用引号形式）
            if echo "$rest" | grep -q '#include[[:space:]]*<'; then
                inc="$(echo "$rest" | sed -n 's/.*<\(.*\)>.*/\1/p')"
                if ! echo "$inc" | grep -qE "$MIDDLEWARE_OK"; then
                    echo "❌ [$dir] $f:$line 角括号 include 非白名单: <$inc>"
                    FAIL=1
                fi
            fi
            # 引号/角括号形式都禁止的芯片业务头
            if echo "$rest" | grep -qE "$FORBIDDEN"; then
                echo "❌ [$dir] $f:$line 疑似芯片业务 SDK 头: $(echo "$rest" | sed 's/^[[:space:]]*//')"
                FAIL=1
            fi
        done < <(grep -n '#include' "$f")
    done < <(find "$dir" \( -name '*.c' -o -name '*.h' \) -type f)
done
if [ "$FAIL" = "$FAIL_BEFORE" ]; then
    echo "✅ 分层 include 检查通过（app/modules/features）"
else
    echo "❌ 分层 include 检查发现违规"
fi
FAIL_BEFORE=$FAIL

# ---------- 1.5) 芯片资源档案与配置纪律 ----------
# 2) 芯片资源档案必须存在：core/api/axk_config.h 会无条件包含该文件名
for chip in bl602 bl616cl; do
    if [ ! -f "chips/$chip/config/axk_resource_cfg.h" ]; then
        echo "❌ 缺少芯片资源档案: chips/$chip/config/axk_resource_cfg.h（core 无条件包含它，缺失即构建失败）"
        FAIL=1
    fi
done

# 3) core/ 中的芯片配置头白名单：只允许 axk_resource_cfg.h
#    以 chips/*/config 下的头文件名作为"芯片配置头"集合
CHIP_CFG_NAMES="$(find chips/*/config -maxdepth 1 -name '*.h' -printf '%f\n' 2>/dev/null | sort -u)"
if [ -n "$CHIP_CFG_NAMES" ]; then
    while IFS= read -r f; do
        while IFS=: read -r line rest; do
            inc="$(echo "$rest" | sed -n 's/.*#include[[:space:]]*["<]\([^">]*\)[">].*/\1/p')"
            [ -n "$inc" ] || continue
            base="$(basename "$inc")"
            if echo "$CHIP_CFG_NAMES" | grep -qxF "$base" && [ "$base" != "axk_resource_cfg.h" ]; then
                echo "❌ [core] $f:$line 不允许包含芯片配置头: $base（唯一允许的是 axk_resource_cfg.h）"
                FAIL=1
            fi
        done < <(grep -n '#include' "$f")
    done < <(find core -path 'core/port' -prune -o \( -name '*.c' -o -name '*.h' \) -type f -print)
fi

# 4) 资源与策略宏的定义点唯一：.c 中不得重复定义 core/api/axk_config.h 里的宏
CFG_MACROS="$(grep -oE '^#define (AXK_[A-Z0-9_]+)' core/api/axk_config.h | awk '{print $2}')"
for m in $CFG_MACROS; do
    dup="$(grep -rn --include='*.c' "^[[:space:]]*#define[[:space:]]\+$m\b" \
            core/src core/internal app modules features 2>/dev/null)"
    if [ -n "$dup" ]; then
        echo "❌ .c 中重复定义了配置宏 $m（取值定义点必须唯一）："
        echo "$dup" | sed 's/^/     /'
        FAIL=1
    fi
done

# 4b) 资源/策略类宏必须定义在 core/api/axk_config.h 中，不得写在 .c 里
RES_PATTERN='(AXK_|BAIDU_RTC_)[A-Z0-9_]*(BUF[A-Z0-9_]*|SIZE|SAMPLES|STACK|TIMEOUT|_MS|COUNT|_MAX|_MIN|STEP|WAIT|_PRIO)'
RES_VIOLATION="$(grep -rnE --include='*.c' "^[[:space:]]*#define[[:space:]]+${RES_PATTERN}" \
                  core/src core/internal app modules features 2>/dev/null)"
if [ -n "$RES_VIOLATION" ]; then
    echo "❌ 资源/策略类宏必须定义在 core/api/axk_config.h（取值定义点唯一）："
    echo "$RES_VIOLATION" | sed 's/^/     /'
    FAIL=1
fi
if [ "$FAIL" = "$FAIL_BEFORE" ]; then
    echo "✅ 芯片档案与配置纪律检查通过"
else
    echo "❌ 芯片档案与配置纪律检查发现违规"
fi

# ---------- 2) ABI 符号检查 ----------
if [ -n "$ELF" ]; then
    [ -f "$ELF" ] || { echo "❌ ELF 不存在: $ELF"; exit 1; }
    case "$CHIP" in
        bl616cl)
            # BL616CL 当前不包含 OTA 与授权校验预编译库，
            # 只核对共享符号与音频链路符号（见 ABI 桩方案文档）。
            ABI_FIRMWARE_SYMS="set_sys_voic_index uart_send_data uart_ota_send_data uart_set_baudrate aiio_ring_buff_flush aiio_ring_buff_init aiio_ring_buff_push_data aiio_ring_buff_pop_data aiio_ring_buff_get_size ef_set_str ef_get_str ef_set_u8 ef_get_u8 ota_running audio_enable g_wifi_sta_is_connected version_info printf_enble"
            ABI_PREBUILT_SYMS="vb6824_set_volume read_vb6824_data_task read_vb6824_data_task_handle at_ring_buff_s"
            ;;
        *)
            # 预编译库引用、须由固件侧提供的符号（勿改名）
            ABI_FIRMWARE_SYMS="set_sys_voic_index uart_send_data uart_ota_send_data uart_set_baudrate aiio_ring_buff_flush aiio_ring_buff_init aiio_ring_buff_push_data aiio_ring_buff_pop_data aiio_ring_buff_get_size ef_set_str ef_get_str ef_set_u8 ef_get_u8"
            # 预编译库导出、业务代码依赖的符号（勿改名）
            ABI_PREBUILT_SYMS="vb6824_enter_factory_mode vb6824_exit_factory_mode vb6824_set_volume vb6824_wake_up read_vb6824_data_task set_asr_callback set_record_report_callback set_uart_wakeup_callback http_ota_task uart_ota_task ota_running at_ring_buff_s syn_user_info"
            ;;
    esac

    # 选一个可读 RISC-V ELF 的 nm：显式 $NM > PATH 中的交叉 nm > 芯片工具链自带 > 系统 nm
    NM_BIN="${NM:-}"
    if [ -z "$NM_BIN" ]; then
        for cand in riscv64-unknown-elf-nm riscv64-unknown-elf-nm.exe nm; do
            if command -v "$cand" >/dev/null 2>&1; then NM_BIN="$cand"; break; fi
        done
    fi
    if [ -z "$NM_BIN" ]; then
        tc_bin="chips/$CHIP/sdk/toolchain/riscv/$(uname | cut -d '_' -f1)/bin"
        for cand in "$tc_bin/riscv64-unknown-elf-nm" "$tc_bin/riscv64-unknown-elf-nm.exe"; do
            if [ -x "$cand" ]; then NM_BIN="$cand"; break; fi
        done
    fi

    # 区分"工具不可用"与"符号真缺失"：前者不得报成符号缺失
    if [ -z "$NM_BIN" ]; then
        echo "⚠️ 未找到可用的 nm，ABI 符号核对未执行（需 binutils，或交叉工具链自带的 riscv64-unknown-elf-nm）"
        echo "   注意：这仅表示本项检查未执行，不代表符号缺失"
        SKIP=1
    else
        NM_DUMP="$(mktemp)"
        "$NM_BIN" "$ELF" > "$NM_DUMP" 2>/dev/null
        if [ ! -s "$NM_DUMP" ]; then
            echo "❌ $NM_BIN 无法读取 $ELF（无符号输出），请改用交叉工具链的 nm 或设置 NM=<nm 路径>"
            FAIL=1
        else
            # 数据符号允许位于只读段（const 结构体在 nm 输出中记为 R）
            for sym in $ABI_FIRMWARE_SYMS $ABI_PREBUILT_SYMS; do
                if ! grep -qE " [TDBR] $sym\$" "$NM_DUMP"; then
                    echo "❌ ABI 符号缺失: $sym"
                    FAIL=1
                fi
            done
            echo "✅ ABI 符号检查完成（芯片: $CHIP，$(echo $ABI_FIRMWARE_SYMS $ABI_PREBUILT_SYMS | wc -w) 个关键符号）"
        fi
        rm -f "$NM_DUMP"
    fi
fi

if [ "$FAIL" != "0" ]; then
    echo "❌ 架构自检发现违规，请修复后重试"
    exit 1
fi
if [ "$SKIP" = "1" ]; then
    echo "⚠️ 架构自检完成，但 ABI 符号核对未执行（环境缺少 nm）"
    exit 2
fi
echo "✅ 架构自检全部通过"
