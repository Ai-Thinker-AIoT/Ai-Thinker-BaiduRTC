#!/usr/bin/env bash
# 芯片参数对照：导出两颗芯片各自生效的 AXK_* 取值并比对
#
# 原理：用主机 gcc 只做预处理（-E -dM），包含 core/api/axk_config.h 与该芯片的
# 档案目录，即可看到该芯片实际生效的取值；不需要交叉工具链，也不依赖完整构建。
#
# 用途：
#   - 分家前：确认两颗芯片取值一致（`--expect-identical` 时为验收标准）；
#   - 分家后：确认"只有预期分家的项不同"，其余项两芯片保持一致。
#
# 用法：
#   tools/macro-dump.sh                       # 打印两颗芯片的取值与差异
#   tools/macro-dump.sh --expect-identical    # 存在差异时以非零退出
#
# 退出码：0 = 正常（或未启用严格模式）；1 = 严格模式下存在差异；2 = 用法/环境错误

set -u

ROOT=$(cd "$(dirname "$0")/.." && pwd)
cd "$ROOT" || exit 2

EXPECT_IDENTICAL=0
if [ "${1:-}" = "--expect-identical" ]; then
    EXPECT_IDENTICAL=1
fi

if ! command -v gcc >/dev/null 2>&1; then
    echo "找不到 gcc（本工具只需主机 gcc 做预处理）" >&2
    exit 2
fi

TMPDIR_LOCAL=$(mktemp -d)
trap 'rm -rf "$TMPDIR_LOCAL"' EXIT

dump_chip() {
    local chip="$1"
    local out="$2"
    gcc -E -dM -I core/api -I "chips/${chip}/config" \
        -include axk_config.h - </dev/null 2>"$TMPDIR_LOCAL/${chip}.err" \
        | grep -E "^#define AXK_" \
        | grep -vE "^#define AXK_(CONFIG_H|RESOURCE_CFG_H) " \
        | sort >"$out"

    if [ ! -s "$out" ]; then
        echo "导出失败：$chip（检查 chips/${chip}/config/axk_resource_cfg.h 是否存在）" >&2
        sed 's/^/    /' "$TMPDIR_LOCAL/${chip}.err" >&2
        exit 2
    fi
}

for chip in bl602 bl616cl; do
    dump_chip "$chip" "$TMPDIR_LOCAL/${chip}.txt"
    printf '%-8s 生效的 AXK_* 宏：%s 个\n' "$chip" "$(wc -l <"$TMPDIR_LOCAL/${chip}.txt")"
done

echo
echo "── 两芯片取值差异 ──"
if diff -u "$TMPDIR_LOCAL/bl602.txt" "$TMPDIR_LOCAL/bl616cl.txt" >"$TMPDIR_LOCAL/diff.txt"; then
    echo "无差异：两颗芯片当前取值完全一致"
    exit 0
fi

echo "存在以下差异（< BL602，> BL616CL）："
grep -E "^[+-]#define" "$TMPDIR_LOCAL/diff.txt" | sed 's/^/    /'

if [ "$EXPECT_IDENTICAL" -eq 1 ]; then
    echo
    echo "❌ 严格模式：要求两芯片取值一致，但存在上述差异"
    exit 1
fi

exit 0
