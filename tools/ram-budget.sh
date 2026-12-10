#!/usr/bin/env bash
#
# 资源占用报告与余量红线
#
# 背景：静态缓冲占用（bss）会挤占堆与栈的可用空间，而两颗芯片的 RAM 规模不同；
# 某个芯片上的缓冲调整不应压在另一个芯片身上。本脚本让"还剩多少"在构建后可见，
# 避免木桶效应只能事后从运行期故障中发现。
#
# 统计口径：
#   - 静态占用 = ELF 的 data + bss（text 在 Flash 中执行，不占 RAM）；
#   - 可用 RAM  = 链接脚本中供应用使用的 RAM 区域之和（见下方区域名单）；
#     WiFi 专属区域（ram_wifi）、外部 PSRAM（ram_psram）与休眠保留区不计入；
#   - 剩余      = 可用 RAM − 静态占用（堆与栈的可分配空间）。
#
# 用法：
#   tools/ram-budget.sh            # 报告；低于下限给出提示
#   tools/ram-budget.sh --strict   # 低于下限以非零退出（供提交前/CI 使用）
#   tools/ram-budget.sh --update   # 以当前测量值刷新 tools/ram-baseline.txt 的基线
#
# 退出码：0 = 正常；1 = --strict 且存在低于下限的芯片；2 = 用法/环境错误

set -u

ROOT=$(cd "$(dirname "$0")/.." && pwd)
cd "$ROOT" || exit 2

STRICT=0
UPDATE=0
case "${1:-}" in
    --strict) STRICT=1 ;;
    --update) UPDATE=1 ;;
    "") ;;
    *) echo "用法: $0 [--strict|--update]"; exit 2 ;;
esac

BASELINE="tools/ram-baseline.txt"
[ -f "$BASELINE" ] || { echo "缺少基线文件: $BASELINE"; exit 2; }

# 各芯片的构建产物与链接 map
elf_of() {
    case "$1" in
        bl616cl) echo "chips/bl616cl/build/build/build_out/axk_bl616cl.elf" ;;
        bl602)   echo "chips/bl602/build/build_out/axk.elf" ;;
    esac
}
map_of() {
    case "$1" in
        bl616cl) echo "chips/bl616cl/build/build/build_out/axk_bl616cl.map" ;;
        bl602)   echo "chips/bl602/build/build_out/axk.map" ;;
    esac
}

# 计入应用可用的 RAM 区域（其余 ram* 区域不计入，见文件头说明）
APP_RAM_REGIONS="^ram$|^ram_tcm$|^ram_nocache$"
# 已知但不计入的区域（出现未列出的 ram* 区域时给出提示，避免被静默忽略）
KNOWN_OTHER_REGIONS="^ram_wifi$|^ram_psram$|^hbn_memory$"

# 选定可读 ELF 的 size 工具
SIZE_BIN="${SIZE:-}"
if [ -z "$SIZE_BIN" ]; then
    for cand in riscv64-unknown-elf-size size; do
        if command -v "$cand" >/dev/null 2>&1; then SIZE_BIN="$cand"; break; fi
    done
fi
[ -n "$SIZE_BIN" ] || { echo "未找到 size 工具（binutils）"; exit 2; }

OBJDUMP_BIN="${OBJDUMP:-}"
if [ -z "$OBJDUMP_BIN" ]; then
    for cand in riscv64-unknown-elf-objdump objdump; do
        if command -v "$cand" >/dev/null 2>&1; then OBJDUMP_BIN="$cand"; break; fi
    done
fi

# 镜像末尾的对齐填充段：该段无实际内容，仅把镜像补齐到边界（链接脚本用 ALIGN
# 生成），但 size 会把它计入 bss。它不是 RAM 占用，且其长度随镜像跨边界而跳变，
# 因此统计静态占用时必须剔除，否则 ≤1KB 的跳变会被误读为内存增长。
padding_of() {
    local pad=""
    if [ -n "$OBJDUMP_BIN" ]; then
        pad=$("$OBJDUMP_BIN" -h "$1" 2>/dev/null \
              | awk '$2 == ".last_section" { print strtonum("0x" $3); exit }')
    fi
    echo "${pad:-0}"
}

region_total() {   # $1 = map 文件
    local map="$1"
    [ -f "$map" ] || { echo ""; return; }
    grep -A30 "Memory Configuration" "$map" 2>/dev/null \
        | awk -v want="$APP_RAM_REGIONS" -v other="$KNOWN_OTHER_REGIONS" '
            /^[A-Za-z_][A-Za-z0-9_]* +0x/ {
                name=$1; len=$3;
                if (name ~ want)  { total += strtonum(len) }
                else if (name ~ /^ram/ && name !~ other) { unknown = unknown " " name }
            }
            END { printf "%d %s\n", total, unknown }'
}

FAIL=0
printf '%-8s %10s %8s %10s | %10s %10s %10s | %s\n' \
       芯片 text data bss 可用RAM 静态占用 剩余 状态
for chip in bl602 bl616cl; do
    elf="$(elf_of "$chip")"
    if [ ! -f "$elf" ]; then
        printf '%-8s %s\n' "$chip" "未找到产物（先构建：make CHIP=$chip）"
        FAIL=1
        continue
    fi

    read -r text data bss < <("$SIZE_BIN" "$elf" | awk 'NR==2 {print $1, $2, $3}')
    read -r ram_total unknown < <(region_total "$(map_of "$chip")")
    [ -n "${ram_total:-}" ] || ram_total=0

    padding=$(padding_of "$elf")
    # 剔除镜像对齐填充，得到真实静态 RAM 占用
    static_used=$((data + bss - padding))
    remain=$((ram_total - static_used))

    base_line=$(grep -E "^${chip}[[:space:]]" "$BASELINE" | head -1)
    base_ram=$(echo "$base_line" | sed -n 's/.*ram=\([0-9]*\).*/\1/p')
    floor=$(echo "$base_line" | sed -n 's/.*floor=\([0-9]*\).*/\1/p')
    [ -n "${base_ram:-}" ] || base_ram=$static_used
    [ -n "${floor:-}" ] || floor=0
    delta=$((static_used - base_ram))

    status="正常"
    if [ "$ram_total" -eq 0 ]; then
        status="无 map，未计算剩余"
    elif [ "$remain" -lt "$floor" ]; then
        status="低于下限 ${floor}"
        FAIL=1
    fi

    printf '%-8s %10s %8s %10s | %10s %10s %10s | %s (静态较基线 %+d)\n' \
        "$chip" "$text" "$data" "$bss" "$ram_total" "$static_used" "$remain" "$status" "$delta"

    if [ -n "$unknown" ]; then
        echo "        提示：出现未归类 RAM 区域:${unknown}（未计入可用 RAM，请确认是否需要计入）"
    fi

    if [ "$UPDATE" -eq 1 ]; then
        tmp=$(mktemp)
        sed "s/^\(${chip}[[:space:]]*text=\)[0-9]*\( data=\)[0-9]*\( ram=\)[0-9]*/\1${text}\2${data}\3${static_used}/" \
            "$BASELINE" > "$tmp" && mv "$tmp" "$BASELINE"
    fi
done

if [ "$UPDATE" -eq 1 ]; then
    echo "已刷新基线: $BASELINE"
    exit 0
fi

if [ "$FAIL" -ne 0 ]; then
    if [ "$STRICT" -eq 1 ]; then
        echo "❌ 存在低于余量下限或缺少产物的芯片（--strict）"
        exit 1
    fi
    echo "⚠️  存在需要关注的项目（当前为提示模式；加 --strict 可让其以非零退出）"
fi
exit 0
