/**
 * @file      mcp.c
 * @brief     UART-MCP 协议输出实现
 * @author    Master-Yang
 * @date      2026-08-28
 * @version   1.0.0
 *
 * 事件总线 → MCP JSON 渲染映射：
 * - LLM_TEXT / ASR_TEXT → MCP Text（state:true/false）
 * - CONN_STATE → 状态 JSON（BRTC_*）
 * - PROV_STATE / WAKE / SESSION_STATE → legacy 状态串（4.NetCFG / 2.WakeUP / 3.Sleep）
 * - STATUS → 裸行（横幅）或状态 JSON
 * - VOICE_CMD → mcp_set 设备命令
 * 输出经 printf_at（SDK console，ABI 符号）。
 *
 * 输入侧注册两个 CLI 命令：mcp-tool（MCU 工具注册，只校验并回 OK）、
 * mcp-responsive（MCU 执行应答，发布 AXK_EVENT_MCP_RESPONSE）。
 */

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <FreeRTOS.h>
#include <task.h>

#include <cli.h>
#include <cJSON.h>

#include "axk_module.h"
#include "axk_event.h"
#include "mcp.h"
#include "led.h"
#include "axk_sensor_cache.h"

/* SDK console 输出（ABI：定义于 SDK debug.c，勿改名） */
extern int printf_at(const char *fmt, ...);

#define CLI_MSG_INFO "{\"role\":\"AI board\",\"msgType\":\"status\",\"data\":\"%s\"}\r\n"
#define MCP_TEXT_OPEN "{\"role\":\"AI board\",\"msgType\":\"MCP Text\",\"data\":{\"state\":true,\"text\":\"%.*s\"}}\r\n"
#define MCP_TEXT_CLOSE "{\"role\":\"AI board\",\"msgType\":\"MCP Text\",\"data\":{\"state\":false}}\r\n"
#define MCP_SET_JSON \
    "{\"role\":\"AI board\",\"msgType\":\"mcp_set\",\"tools\":\"%s\"," \
    "\"data\":{\"cmd\":\"%s\",\"cmd_id\":%u}}\r\n"
#define MCP_SET_JSON_VALUE \
    "{\"role\":\"AI board\",\"msgType\":\"mcp_set\",\"tools\":\"%s\"," \
    "\"data\":{\"cmd\":\"%s\",\"cmd_id\":%u,\"value\":%d}}\r\n"

/**
 * @brief 连接状态 → 状态串。
 */
static const char *conn_status_text(int state)
{
    switch (state) {
    case AXK_CONN_CONNECTING:   return "BRTC_CONNECTING";
    case AXK_CONN_WAIT_PARAM:   return "BRTC_WAIT_PARAM";
    case AXK_CONN_READY:        return "BRTC_READY";
    case AXK_CONN_DISCONNECTED: return "BRTC_DISCONNECTED";
    case AXK_CONN_FAILED:       return "BRTC_CONNECT_FAIL";
    default:                    return "";
    }
}

/**
 * @brief MCU 下发的 CLI JSON 可能超过单行缓冲：把 argv 重新拼成完整 JSON。
 * @param[in]  argc  参数个数
 * @param[in]  argv  参数表
 * @return 堆缓冲区（调用方 vPortFree）；内存不足返回 NULL
 */
static char *mcp_join_args(int argc, char **argv)
{
    size_t total = 1;
    char *buf;
    char *p;
    int i;

    for (i = 1; i < argc; i++) {
        total += strlen(argv[i]) + 1;
    }
    buf = (char *)pvPortMalloc(total);
    if (buf == NULL) {
        return NULL;
    }
    p = buf;
    for (i = 1; i < argc; i++) {
        size_t n = strlen(argv[i]);

        if (i > 1) {
            *p++ = ' ';
        }
        memcpy(p, argv[i], n);
        p += n;
    }
    *p = '\0';
    return buf;
}

/**
 * @brief 回 MCU 一条状态应答（单 CRLF）。
 */
static void mcp_cli_status(const char *data)
{
    printf_at("{\"role\":\"AI board\",\"msgType\":\"status\","
              "\"data\":\"%s\"}\r\n", data);
}

/**
 * @brief 回 MCU 一条错误状态应答。
 */
static void mcp_cli_error(const char *reason)
{
    printf_at("{\"role\":\"AI board\",\"msgType\":\"status\","
              "\"data\":\"ERROR:%s\"}\r\n", reason);
}

/**
 * @brief mcp-tool：校验 MCU 工具注册并回 OK；不保存工具表、不转发云端。
 *
 * 入参格式：mcp-tool {"role":"MCU","msgType":"MCP","data":{"tools":[...]}}
 */
static void mcp_cli_tool(char *buf, int len, int argc, char **argv)
{
    char *raw;
    cJSON *root;
    cJSON *role;
    cJSON *msg_type;
    cJSON *data;
    cJSON *tools;
    int count;

    (void)buf; (void)len;

    raw = mcp_join_args(argc, argv);
    if (raw == NULL) {
        mcp_cli_error("out of memory");
        return;
    }
    root = cJSON_Parse(raw);
    vPortFree(raw);
    if (root == NULL) {
        mcp_cli_error("invalid json");
        return;
    }

    role = cJSON_GetObjectItem(root, "role");
    msg_type = cJSON_GetObjectItem(root, "msgType");
    data = cJSON_GetObjectItem(root, "data");
    if (role == NULL || role->type != cJSON_String ||
        role->valuestring == NULL || strcmp(role->valuestring, "MCU") != 0) {
        cJSON_Delete(root);
        mcp_cli_error("invalid role");
        return;
    }
    if (msg_type == NULL || msg_type->type != cJSON_String ||
        msg_type->valuestring == NULL ||
        strcmp(msg_type->valuestring, "MCP") != 0) {
        cJSON_Delete(root);
        mcp_cli_error("invalid msgType");
        return;
    }
    if (data == NULL || data->type != cJSON_Object) {
        cJSON_Delete(root);
        mcp_cli_error("invalid data");
        return;
    }
    tools = cJSON_GetObjectItem(data, "tools");
    if (tools == NULL || tools->type != cJSON_Array) {
        cJSON_Delete(root);
        mcp_cli_error("invalid tools");
        return;
    }

    count = cJSON_GetArraySize(tools);
    printf("[MCP] mcp-tool: %d tools received (not stored)\r\n", count);
    cJSON_Delete(root);
    mcp_cli_status("OK");
}

/**
 * @brief mcp-responsive：解析 MCU 执行结果并发布事件。
 *
 * 入参格式：mcp-responsive {"role":"MCU","msgType":"status","data":"true"}
 */
static void mcp_cli_responsive(char *buf, int len, int argc, char **argv)
{
    char *raw;
    cJSON *root;
    cJSON *role;
    cJSON *msg_type;
    cJSON *data;
    axk_event_mcp_response_t ev;
    bool ok;

    (void)buf; (void)len;

    raw = mcp_join_args(argc, argv);
    if (raw == NULL) {
        mcp_cli_error("out of memory");
        return;
    }
    root = cJSON_Parse(raw);
    vPortFree(raw);
    if (root == NULL) {
        mcp_cli_error("invalid json");
        return;
    }

    role = cJSON_GetObjectItem(root, "role");
    msg_type = cJSON_GetObjectItem(root, "msgType");
    data = cJSON_GetObjectItem(root, "data");
    if (role == NULL || role->type != cJSON_String ||
        role->valuestring == NULL || strcmp(role->valuestring, "MCU") != 0) {
        cJSON_Delete(root);
        mcp_cli_error("invalid role");
        return;
    }
    if (msg_type == NULL || msg_type->type != cJSON_String ||
        msg_type->valuestring == NULL ||
        strcmp(msg_type->valuestring, "status") != 0) {
        cJSON_Delete(root);
        mcp_cli_error("invalid msgType");
        return;
    }
    if (data == NULL) {
        cJSON_Delete(root);
        mcp_cli_error("invalid data");
        return;
    }

    if (data->type == cJSON_String && data->valuestring != NULL) {
        if (strcmp(data->valuestring, "true") == 0) {
            ok = true;
        } else if (strcmp(data->valuestring, "false") == 0) {
            ok = false;
        } else {
            cJSON_Delete(root);
            mcp_cli_error("invalid data");
            return;
        }
    } else if (data->type == cJSON_True) {
        ok = true;
    } else if (data->type == cJSON_False) {
        ok = false;
    } else {
        cJSON_Delete(root);
        mcp_cli_error("invalid data");
        return;
    }

    ev.ok = ok;
    axk_event_publish(AXK_EVENT_MCP_RESPONSE, &ev);
    printf("[MCP] responsive ok=%d\r\n", ok ? 1 : 0);
    cJSON_Delete(root);
}

/**
 * @brief led-state：CH32 切到 M64 时同步 8 个设备的开关掩码和亮度。
 *
 * 入参格式：led-state <hex> [level]，bit0..bit7 对应灯/风扇/窗帘/门锁/电视/扫地机/插座/马桶；
 * level 0..16，缺省 8。
 */
static void mcp_cli_led_state(char *buf, int len, int argc, char **argv)
{
    uint8_t mask = 0;
    uint8_t level = 8;
    const char *s;

    (void)buf;
    (void)len;

    if (argc >= 2 && argv[1] != NULL) {
        s = argv[1];
        while (*s != '\0') {
            uint8_t v;

            if (*s >= '0' && *s <= '9') {
                v = (uint8_t)(*s - '0');
            } else if (*s >= 'a' && *s <= 'f') {
                v = (uint8_t)(*s - 'a' + 10);
            } else if (*s >= 'A' && *s <= 'F') {
                v = (uint8_t)(*s - 'A' + 10);
            } else {
                break;
            }
            mask = (uint8_t)((mask << 4) | v);
            s++;
        }
    }

    if (argc >= 3 && argv[2] != NULL) {
        int v = atoi(argv[2]);
        if (v < 0) {
            v = 0;
        }
        if (v > 16) {
            v = 16;
        }
        level = (uint8_t)v;
    }

    axk_led_set_mask(mask, level);
    printf("[LED] state mask=0x%02X level=%u\r\n", mask, level);
}

/**
 * @brief sht30：CH32 上报的最新温湿度（temp_x10 / rh_x10）。
 */
static void mcp_cli_sht30(char *buf, int len, int argc, char **argv)
{
    (void)buf;
    (void)len;

    if (argc >= 3 && argv[1] != NULL && argv[2] != NULL) {
        axk_sensor_cache_set((int16_t)atoi(argv[1]), (uint16_t)atoi(argv[2]));
    }
}

/**
 * @brief sht30-clear：切到 CH32 模式时清除旧的 M64 侧缓存。
 */
static void mcp_cli_sht30_clear(char *buf, int len, int argc, char **argv)
{
    (void)buf;
    (void)len;
    (void)argc;
    (void)argv;
    axk_sensor_cache_clear();
}

/* MCU 输入侧命令：工具注册、执行应答、灯状态、温湿度同步（与 AI→MCU 输出共用串口控制台） */
static const struct cli_command s_mcp_cmds[] = {
    {"mcp-tool", "uart mcp tool registration", mcp_cli_tool},
    {"mcp-responsive", "uart mcp execution response", mcp_cli_responsive},
    {"led-state", "led state mask from CH32", mcp_cli_led_state},
    {"sht30", "sht30 <temp_x10> <rh_x10>", mcp_cli_sht30},
    {"sht30-clear", "clear sht30 cache", mcp_cli_sht30_clear},
};

/**
 * @brief 事件回调：渲染 MCP 输出。
 */
static void mcp_evt_cb(axk_event_id_t id, const void *payload, void *arg)
{
    (void)arg;
    switch (id) {
    case AXK_EVENT_LLM_TEXT: {
        const axk_event_llm_text_t *e =
            (const axk_event_llm_text_t *)payload;
        if (e->end) {
            printf_at(MCP_TEXT_CLOSE);
        } else if (e->text != NULL) {
            printf_at(MCP_TEXT_OPEN, (int)e->len, e->text);
        }
        break;
    }
    case AXK_EVENT_ASR_TEXT: {
        const axk_event_asr_text_t *e =
            (const axk_event_asr_text_t *)payload;
        printf_at(MCP_TEXT_OPEN, (int)e->len, e->text);
        break;
    }
    case AXK_EVENT_CONN_STATE: {
        const axk_event_conn_state_t *e =
            (const axk_event_conn_state_t *)payload;
        printf_at(CLI_MSG_INFO, conn_status_text(e->state));
        break;
    }
    case AXK_EVENT_PROV_STATE:
        printf_at(CLI_MSG_INFO, "4.NetCFG");
        break;
    case AXK_EVENT_WAKE:
        printf_at(CLI_MSG_INFO, "2.WakeUP");
        break;
    case AXK_EVENT_SESSION_STATE: {
        const axk_event_session_state_t *e =
            (const axk_event_session_state_t *)payload;
        if (e->state == AXK_SESSION_IDLE) {
            printf_at(CLI_MSG_INFO, "3.Sleep");
        }
        break;
    }
    case AXK_EVENT_STATUS: {
        const axk_event_status_t *e =
            (const axk_event_status_t *)payload;
        if (e->raw) {
            printf_at("%s\r\n", e->text);
        } else {
            printf_at(CLI_MSG_INFO, e->text);
        }
        break;
    }
    case AXK_EVENT_VOICE_CMD: {
        const axk_event_voice_cmd_t *e =
            (const axk_event_voice_cmd_t *)payload;
        if (e->has_value) {
            printf_at(MCP_SET_JSON_VALUE,
                      (e->tool != NULL) ? e->tool : "",
                      (e->action != NULL) ? e->action : "",
                      (unsigned)e->cmd_id, e->value);
        } else {
            printf_at(MCP_SET_JSON,
                      (e->tool != NULL) ? e->tool : "",
                      (e->action != NULL) ? e->action : "",
                      (unsigned)e->cmd_id);
        }
        break;
    }
    default:
        break;
    }
}

/**
 * @brief 模块初始化：订阅事件并注册 MCU 输入命令。
 */
static int mcp_init(void)
{
    axk_event_subscribe(AXK_EVENT_LLM_TEXT, mcp_evt_cb, NULL);
    axk_event_subscribe(AXK_EVENT_ASR_TEXT, mcp_evt_cb, NULL);
    axk_event_subscribe(AXK_EVENT_CONN_STATE, mcp_evt_cb, NULL);
    axk_event_subscribe(AXK_EVENT_PROV_STATE, mcp_evt_cb, NULL);
    axk_event_subscribe(AXK_EVENT_WAKE, mcp_evt_cb, NULL);
    axk_event_subscribe(AXK_EVENT_SESSION_STATE, mcp_evt_cb, NULL);
    axk_event_subscribe(AXK_EVENT_STATUS, mcp_evt_cb, NULL);
    axk_event_subscribe(AXK_EVENT_VOICE_CMD, mcp_evt_cb, NULL);

    /* MCU 输入侧命令：mcp-tool / mcp-responsive（JSON 含引号，须保留） */
    set_preserve_quotes(1);
    aos_cli_register_commands(s_mcp_cmds,
                              sizeof(s_mcp_cmds) / sizeof(s_mcp_cmds[0]));
    return 0;
}

/* MCP 模块描述符 */
const axk_module_t g_axk_mcp_module = {
    .name = "mcp",
    .init = mcp_init,
};
