#!/usr/bin/env bash
# 产物比对：判断两份固件是否"除构建时刻串外完全相同"
#
# 背景：镜像里嵌有编译时刻字符串，每次构建都会变化，因此逐字节比对必然不同。
# 已知两类来源：
#   1. SDK 版本横幅 "Build:HH:MM:SS, Mon DD YYYY"；
#   2. 源码使用 __DATE__ / __TIME__ 形成的 "HH:MM:SS" 与 "Mmm DD YYYY" 字面量。
# 本脚本按这三类模式排除差异，并打印排除段数与位置，便于核对没有被误排除的内容。
#
# 用途：验证"某次改动没有改变行为"——比只看尺寸更严格（尺寸相同不代表机器码相同）。
#
# 用法：
#   tools/bin-compare.sh <基准固件> <待比较固件>
#
# 退出码：0 = 除构建时刻串外完全相同；1 = 存在其它差异（打印偏移与数量）；2 = 用法/文件错误

set -u

if [ $# -ne 2 ]; then
    echo "用法: $0 <基准固件> <待比较固件>"
    exit 2
fi

a="$1"
b="$2"
[ -f "$a" ] || { echo "文件不存在: $a"; exit 2; }
[ -f "$b" ] || { echo "文件不存在: $b"; exit 2; }

sa=$(stat -c%s "$a")
sb=$(stat -c%s "$b")
if [ "$sa" != "$sb" ]; then
    echo "❌ 尺寸不同：$sa vs $sb 字节"
    exit 1
fi

# 收集需排除的字节区间（"起始:长度"），逐项打印来源
RANGES=""
add_ranges() {   # $1=文件 $2=匹配模式 $3=区间长度 $4=来源说明
    local off count=0
    while read -r off; do
        [ -n "$off" ] || continue
        RANGES="$RANGES $off:$3"
        count=$((count + 1))
    done <<EOF
$(grep -aboE "$2" "$1" 2>/dev/null | cut -d: -f1)
EOF
    [ "$count" -gt 0 ] && echo "排除：$4（$1，$count 段）"
    return 0
}

# 1) SDK 版本横幅：窗口取 40 字节（"Build:HH:MM:SS, Mon DD YYYY" 约 27 字节，留余量）
add_ranges "$a" "Build:" 40 "构建横幅"
add_ranges "$b" "Build:" 40 "构建横幅"
# 2) __TIME__："HH:MM:SS"
add_ranges "$a" "[0-9][0-9]:[0-9][0-9]:[0-9][0-9]" 8 "编译时刻（时间）"
add_ranges "$b" "[0-9][0-9]:[0-9][0-9]:[0-9][0-9]" 8 "编译时刻（时间）"
# 3) __DATE__："Mmm DD YYYY"（日期为空格补齐的两位）
add_ranges "$a" "(Jan|Feb|Mar|Apr|May|Jun|Jul|Aug|Sep|Oct|Nov|Dec) [ 0-9][0-9] [0-9][0-9][0-9][0-9]" 11 "编译时刻（日期）"
add_ranges "$b" "(Jan|Feb|Mar|Apr|May|Jun|Jul|Aug|Sep|Oct|Nov|Dec) [ 0-9][0-9] [0-9][0-9][0-9][0-9]" 11 "编译时刻（日期）"

total=0
outside=0
outside_list=""

while read -r off; do
    [ -n "$off" ] || continue
    total=$((total + 1))
    hit=0
    for r in $RANGES; do
        rs=${r%%:*}
        rl=${r##*:}
        if [ "$off" -ge "$rs" ] && [ "$off" -lt "$((rs + rl))" ]; then
            hit=1
            break
        fi
    done
    if [ "$hit" -eq 0 ]; then
        outside=$((outside + 1))
        [ "$outside" -le 20 ] && outside_list="$outside_list $off"
    fi
done <<EOF
$(cmp -l "$a" "$b" 2>/dev/null | awk '{print $1 - 1}')
EOF

echo "基准: $a"
echo "比对: $b"
echo "尺寸: $sa 字节（相同）"
echo "差异字节总数: $total"

if [ "$outside" -eq 0 ]; then
    echo "✅ 除构建时刻串外完全相同"
    exit 0
fi

echo "❌ 存在构建时刻串之外的差异：$outside 处"
if [ -n "$outside_list" ]; then
    echo "   偏移（十进制）:$outside_list"
fi
exit 1
