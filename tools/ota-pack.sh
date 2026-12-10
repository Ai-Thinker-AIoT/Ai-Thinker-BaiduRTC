#!/usr/bin/env bash
#
# 一键 OTA 打包
#
# 流程：
#   1. 构建 release 版（默认 FW_VERSION）并生成整包镜像（whole_flash_data.bin）
#   2. 构建 OTA 测试版（AXK_OTA_TEST 显式开关，版本=当前版本+0.1）并生成 OTA 镜像（FW_OTA.bin）
#   3. 注入 ai_pack_head（V1.0 + MD5 + 填充）、生成 .md5 与 version.txt
#   4. （可选）打 git tag
#
# 用法：
#   make ota                 # 一键打包（默认芯片 bl602）
#   make ota LANG_TAG=En     # 英文版命名
#   make ota OTA_TAG=0       # 跳过 git tag
#   make ota-preview         # 只打印计划，不构建
#
# 注意：flash 工具的 --build 模式会把生成的镜像写入
# chips/<chip>/sdk/tools/flash_tool/（submodule 工作区，脚本随后立刻复制走）。

set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$REPO_ROOT"

CHIP="${CHIP:-bl602}"
LANG_TAG="${LANG_TAG:-Zh}"
OTA_TAG="${OTA_TAG:-1}"
OUTPUT_BASE="${OUTPUT_BASE:-ota_releases}"
JOBS="${JOBS:-8}"
# 平台（Ai-Thinker OTA Config Tools）会自行加 153 字节头；默认输出裸 FW_OTA。
# 仅当目标通道明确要求工程内 ai_pack_head 时设 AI_PACK_HEAD=1。
AI_PACK_HEAD="${AI_PACK_HEAD:-0}"
PREVIEW=0
[ "${1:-}" = "--preview" ] && PREVIEW=1

# ---------- 读取芯片参考配置 ----------
CFG_H="chips/$CHIP/config/axk_rtc_cfg.h"
[ -f "$CFG_H" ] || { echo "❌ 找不到 $CFG_H（请检查 CHIP）"; exit 1; }

# 上次运行被强杀可能留下备份：先恢复，避免把测试版本当成发布版本
CFG_BAK="$CFG_H.ota-bak"
if [ -f "$CFG_BAK" ]; then
    echo "⚠️ 发现上次中断留下的 $CFG_BAK，先恢复头文件"
    mv -f "$CFG_BAK" "$CFG_H"
fi
CURRENT_VERSION="$(sed -n 's/^#define FW_VERSION "\([0-9][0-9]*\.[0-9][0-9]*\)".*/\1/p' "$CFG_H" | head -1)"
[ -n "$CURRENT_VERSION" ] || { echo "❌ 无法从 $CFG_H 读取 FW_VERSION"; exit 1; }

MAJOR="${CURRENT_VERSION%%.*}"
MINOR="${CURRENT_VERSION##*.}"
RELEASE_VERSION="$CURRENT_VERSION"
OTA_VERSION="$MAJOR.$((MINOR + 1))"
BRANCH_NAME="$(git branch --show-current 2>/dev/null || echo master)"
SAFE_BRANCH="$(echo "$BRANCH_NAME" | tr '/' '_')"
RELEASE_FILENAME="${SAFE_BRANCH}_v${RELEASE_VERSION}_${LANG_TAG}.bin"
OTA_FILENAME="${SAFE_BRANCH}_v${OTA_VERSION}_test_ota_${LANG_TAG}.bin"
RELEASE_DIR="$OUTPUT_BASE/v$RELEASE_VERSION"

FLASH_TOOL_DIR="chips/$CHIP/sdk/tools/flash_tool/chips/$CHIP"
WHOLE_FLASH_BIN="$FLASH_TOOL_DIR/img_create_iot/whole_flash_data.bin"
FW_OTA_BIN="$FLASH_TOOL_DIR/ota/FW_OTA.bin"
BUILD_OUT="chips/$CHIP/build/build_out/axk.bin"

echo "=============================================="
echo " OTA 打包计划（$CHIP）"
echo "  当前版本（$CFG_H）: v$CURRENT_VERSION"
echo "  Release : v$RELEASE_VERSION  ($RELEASE_FILENAME)"
echo "  OTA Test: v$OTA_VERSION      ($OTA_FILENAME)"
echo "  语言标记: $LANG_TAG"
echo "  输出目录: $RELEASE_DIR/"
echo "=============================================="

if [ "$PREVIEW" = "1" ]; then
    echo "（预览模式，未执行任何构建）"
    exit 0
fi

# ---------- 生成整包/OTA 镜像（flash 工具 --build 模式） ----------
# 注意：路径须在仓库根目录下先解析为绝对路径，再进入工具子 shell；
# 相对路径在 (cd ...) 内会被错误解析到 flash_tool 目录。
PT_TOML="$(realpath "chips/$CHIP/sdk/tools/ai_partition/partition_cfg_4M-OTA.toml")"
DTS_BIN="$(realpath "$FLASH_TOOL_DIR/device_tree/04-bl_factory_params_IoTKitA_40M-20220625.dts")"
BOOT2_BIN="$(realpath "$FLASH_TOOL_DIR/builtin_imgs/boot2_isp_bl602_v6.5.1/boot2_iap_release.bin")"
FW_BIN="$(realpath "$BUILD_OUT")"
# VB6824 语音固件（media 分区）：版本取自芯片构建配置 VBFW_SERVER
# 兼容 := 与 :?= 两种赋值写法；realpath 对不存在的路径也会返回，必须显式判存在
VBFW_SERVER="$(sed -n 's/^VBFW_SERVER[[:space:]]*:*=[[:space:]]*\(.*\)/\1/p' "chips/$CHIP/build/proj_config.mk" | head -1)"
MEDIA_REL="chips/$CHIP/vb6824_update/default_${VBFW_SERVER}_update.bin"
if [ -z "$VBFW_SERVER" ] || [ ! -f "$MEDIA_REL" ]; then
    echo "❌ media 语音固件缺失（$MEDIA_REL；VBFW_SERVER=${VBFW_SERVER:-空}）"
    exit 1
fi
MEDIA_BIN="$(realpath "$MEDIA_REL")"

gen_images() {
    local tool_dir="chips/$CHIP/sdk/tools/flash_tool"
    (cd "$tool_dir" && ./bflb_iot_tool-ubuntu --chipname=BL602 --build \
        --pt="$PT_TOML" --dts="$DTS_BIN" --boot2="$BOOT2_BIN" \
        --firmware="$FW_BIN" --media="$MEDIA_BIN")
    # 产物大小护栏：整包应为 4MB 级，OTA 应为百 KB 级；偏小说明生成失败
    local whole_size fwota_size
    whole_size="$(stat -c%s "$WHOLE_FLASH_BIN" 2>/dev/null || echo 0)"
    fwota_size="$(stat -c%s "$FW_OTA_BIN" 2>/dev/null || echo 0)"
    if [ "$whole_size" -lt 1000000 ] || [ "$fwota_size" -lt 100000 ]; then
        echo "❌ 镜像生成异常：whole_flash=${whole_size}B, FW_OTA=${fwota_size}B"
        exit 1
    fi
    # 防旧产物：flash 工具失败时可能保留上一次的镜像，大小护栏拦不住
    if [ "$WHOLE_FLASH_BIN" -ot "$FW_BIN" ] || [ "$FW_OTA_BIN" -ot "$FW_BIN" ]; then
        echo "❌ 镜像未更新（旧于 $FW_BIN），flash 工具未重新生成"
        exit 1
    fi
}

# ---------- Step 1: Release 构建 + 整包镜像 ----------
echo "[1/6] 构建 Release v$RELEASE_VERSION ..."
make clean CHIP="$CHIP" >/dev/null 2>&1
make -j"$JOBS" CHIP="$CHIP" >/dev/null
gen_images

mkdir -p "$RELEASE_DIR"
cp "$WHOLE_FLASH_BIN" "$RELEASE_DIR/$RELEASE_FILENAME"
echo "      ✅ $RELEASE_DIR/$RELEASE_FILENAME ($(stat -c%s "$RELEASE_DIR/$RELEASE_FILENAME") bytes)"

# ---------- Step 2: OTA 测试版构建 + OTA 镜像 ----------
echo "[2/6] 构建 OTA Test v$OTA_VERSION（临时改头文件版本，构建后恢复）..."
cp "$CFG_H" "$CFG_BAK"
restore_cfg() { mv -f "$CFG_BAK" "$CFG_H" 2>/dev/null || true; }
trap restore_cfg EXIT INT TERM
sed -i "s/^#define FW_VERSION \"$CURRENT_VERSION\"/#define FW_VERSION \"$OTA_VERSION\"/" "$CFG_H"
make clean CHIP="$CHIP" >/dev/null 2>&1
make -j"$JOBS" CHIP="$CHIP" >/dev/null
gen_images
restore_cfg
trap - EXIT INT TERM

cp "$FW_OTA_BIN" "$RELEASE_DIR/$OTA_FILENAME"
echo "      ✅ $RELEASE_DIR/$OTA_FILENAME ($(stat -c%s "$RELEASE_DIR/$OTA_FILENAME") bytes)"

# ---------- Step 3: 可选注入 ai_pack_head（V1.0\0UNKN + MD5 + 128 字节填充） ----------
# 平台会再包一层自己的头的场景下，注入本头会让设备写入“本头 + FW_OTA”的
# 非法镜像：OTA 报成功，但重启后 boot2 找不到 BFNP 头，表现为变砖。
if [ "$AI_PACK_HEAD" = "1" ]; then
    echo "[3/6] 注入 ai_pack_head ..."
    OTA_BODY_MD5="$(md5sum "$RELEASE_DIR/$OTA_FILENAME" | cut -d' ' -f1 | tr 'a-f' 'A-F')"
    {
        printf 'V1.0'
        printf '\x00'
        printf 'UNKN'
        printf '%s' "$OTA_BODY_MD5"
        dd if=/dev/zero bs=1 count=128 2>/dev/null
    } > /tmp/ota_head.bin
    cat /tmp/ota_head.bin "$RELEASE_DIR/$OTA_FILENAME" > /tmp/ota_with_head.bin
    mv /tmp/ota_with_head.bin "$RELEASE_DIR/$OTA_FILENAME"
    rm -f /tmp/ota_head.bin
    echo "      ✅ ai_pack_head 注入完成（Body MD5: $OTA_BODY_MD5）"
else
    echo "[3/6] 跳过 ai_pack_head（平台自行加头；需要时 AI_PACK_HEAD=1）"
fi

# ---------- Step 4: MD5 校验文件 ----------
echo "[4/6] 生成 MD5 校验文件 ..."
RELEASE_MD5="$(md5sum "$RELEASE_DIR/$RELEASE_FILENAME" | cut -d' ' -f1)"
OTA_MD5="$(md5sum "$RELEASE_DIR/$OTA_FILENAME" | cut -d' ' -f1)"
echo "$RELEASE_MD5  $RELEASE_FILENAME" > "$RELEASE_DIR/$RELEASE_FILENAME.md5"
echo "$OTA_MD5  $OTA_FILENAME" > "$RELEASE_DIR/$OTA_FILENAME.md5"

# ---------- Step 5: 版本元数据 ----------
echo "[5/6] 生成版本元数据 ..."
{
    echo "BL602 OTA Release Package"
    echo "========================="
    echo "Release Version: v$RELEASE_VERSION"
    echo "OTA Test Version: v$OTA_VERSION"
    echo "Generated: $(date '+%Y-%m-%d %H:%M:%S')"
    echo "Branch: $BRANCH_NAME"
    echo "Git Commit: $(git rev-parse --short HEAD 2>/dev/null || echo unknown)"
    echo ""
    echo "Release Firmware:"
    echo "  File: $RELEASE_FILENAME"
    echo "  Size: $(stat -c%s "$RELEASE_DIR/$RELEASE_FILENAME") bytes"
    echo "  MD5: $RELEASE_MD5"
    echo ""
    echo "OTA Test Firmware:"
    echo "  File: $OTA_FILENAME"
    echo "  Size: $(stat -c%s "$RELEASE_DIR/$OTA_FILENAME") bytes"
    echo "  MD5: $OTA_MD5"
    echo "  Notes: OTA upgrade test file (version +0.1, ai_pack_head=$AI_PACK_HEAD)"
} > "$RELEASE_DIR/version.txt"

# ---------- Step 6: git tag ----------
if [ "$OTA_TAG" = "1" ]; then
    echo "[6/6] 打 git tag v$OTA_VERSION ..."
    if git tag -a "v$OTA_VERSION" -m "OTA release v$OTA_VERSION (release v$RELEASE_VERSION)" 2>/dev/null; then
        echo "      ✅ git tag v$OTA_VERSION 已创建"
    else
        echo "      ⚠️ git tag v$OTA_VERSION 可能已存在，跳过"
    fi
else
    echo "[6/6] 跳过 git tag（OTA_TAG=0）"
fi

echo ""
echo "=== OTA 打包完成 ==="
echo "产物目录: $RELEASE_DIR/"
ls -lh "$RELEASE_DIR/" | awk '{printf "  %-50s %8s\n", $9, $5}'
