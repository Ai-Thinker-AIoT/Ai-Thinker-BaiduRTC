// UTF-8 DFA 解码器实现（axk_baiduRTC_os 内部使用）。
#include "axk_utf8.h"

// 通过 DFA 扫描统计以 NUL 结尾的 UTF-8 字符串中的码点数量。
int axk_utf8_count_code_points(uint8_t *s, size_t *count)
{
    uint32_t codepoint;
    uint32_t state = 0;

    for (*count = 0; *s; ++s) {
        if (!axk_utf8_decode(&state, &codepoint, *s)) {
            *count += 1;
        }
    }

    return state != AXK_UTF8_ACCEPT;
}

// 增量 DFA 解码器：输入一个字节，更新状态和码点。
uint32_t axk_utf8_decode(uint32_t *state, uint32_t *codep, uint32_t byte)
{
    uint32_t type = axk_utf8d[byte];

    *codep = (*state != AXK_UTF8_ACCEPT) ?
             (byte & 0x3fu) | (*codep << 6) :
             (0xff >> type) & (byte);

    *state = axk_utf8d[256 + *state * 16 + type];
    return *state;
}
