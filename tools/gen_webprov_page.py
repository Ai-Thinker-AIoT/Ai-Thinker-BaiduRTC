#!/usr/bin/env python3
"""生成网页配网页面的 gzip C 资源。

输入：
  app/provisioning/webprov/page/webprov.html
  app/provisioning/webprov/page/logo-blue-320.webp
输出：
  app/provisioning/webprov/webprov_page.c

用法：
  python3 tools/gen_webprov_page.py            # 生成
  python3 tools/gen_webprov_page.py --check    # 校验已提交的 C 资源与源文件一致
  python3 tools/gen_webprov_page.py --preview /tmp/webprov-preview.html
"""
import argparse
import base64
import gzip
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
PAGE_DIR = ROOT / "app" / "provisioning" / "webprov" / "page"
SRC = PAGE_DIR / "webprov.html"
LOGO = PAGE_DIR / "logo-blue-320.webp"
OUT_C = ROOT / "app" / "provisioning" / "webprov" / "webprov_page.c"


def load_html():
    html = SRC.read_text(encoding="utf-8")
    logo = base64.b64encode(LOGO.read_bytes()).decode("ascii")
    html = html.replace("{{LOGO}}", "data:image/webp;base64," + logo)
    if "{{LOGO}}" in html:
        sys.exit("页面里的 {{LOGO}} 替换失败")
    return html


def check_html(html):
    problems = []
    if re.search(r"https?://", html):
        problems.append("页面含 http(s) 外链")
    if "SELFTEST" in html or "NETWORKS" in html:
        problems.append("页面含自检或 demo 数据")
    if "@font-face" in html:
        problems.append("页面含外部字体")
    if "{{" in html:
        problems.append("页面仍有未替换的占位符")
    if problems:
        sys.exit("；".join(problems))


def render_c(html):
    gz = gzip.compress(html.encode("utf-8"), compresslevel=9, mtime=0)
    if gz[:2] != b"\x1f\x8b":
        sys.exit("gzip 魔数异常")
    if gzip.decompress(gz) != html.encode("utf-8"):
        sys.exit("gzip 回读与源页面不一致")
    lines = []
    for i in range(0, len(gz), 12):
        chunk = gz[i:i + 12]
        lines.append("    " + ", ".join("0x%02x" % b for b in chunk) + ",")
    body = "\n".join(lines)
    c = f"""/**
 * @file      webprov_page.c
 * @brief     网页配网页面资源（构建期 gzip 压缩，浏览器解压）。
 * @author    Master-Yang
 * @date      2026-11-05
 * @version   2.0.0
 *
 * 自动生成，请勿手改。
 * 源文件：app/provisioning/webprov/page/webprov.html
 * 生成命令：python3 tools/gen_webprov_page.py
 *
 * 页面以 gzip 字节存放，HTTP 层带 Content-Encoding: gzip 直接发送；
 * 设备端不解压，浏览器负责解压。
 */

#include "webprov_page.h"

static const unsigned char s_page_gz[] = {{
{body}
}};

const unsigned char *axk_webprov_page_gz(size_t *len)
{{
    if (len != NULL) {{
        *len = sizeof(s_page_gz);
    }}
    return s_page_gz;
}}
"""
    return c, len(gz), len(html.encode("utf-8"))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--check", action="store_true", help="校验已提交的 webprov_page.c")
    ap.add_argument("--preview", metavar="PATH", help="输出替换 logo 后的 HTML 供本地预览")
    args = ap.parse_args()

    html = load_html()
    check_html(html)
    if args.preview:
        pathlib.Path(args.preview).write_text(html, encoding="utf-8")
        print("预览页面：", args.preview)
    c, gz_len, html_len = render_c(html)

    if args.check:
        if not OUT_C.exists():
            sys.exit("缺少 webprov_page.c，请先运行生成命令")
        old = OUT_C.read_text(encoding="utf-8")
        if old != c:
            sys.exit("webprov_page.c 与页面源文件不一致，请运行 python3 tools/gen_webprov_page.py")
        print("页面资源一致：html=%d B，gzip=%d B" % (html_len, gz_len))
        return

    OUT_C.write_text(c, encoding="utf-8")
    print("生成 webprov_page.c：html=%d B，gzip=%d B，C 源=%d B" % (
        html_len, gz_len, len(c.encode("utf-8"))))


if __name__ == "__main__":
    main()
