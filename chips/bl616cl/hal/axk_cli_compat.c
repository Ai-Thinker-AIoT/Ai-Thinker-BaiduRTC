/**
 * @file      axk_cli_compat.c
 * @brief     BL616CL 控制台命令分发实现
 * @author    Master-Yang
 * @date      2026-09-15
 * @version   1.0.0
 *
 * 实现 cli.h 声明的控制台命令契约：控制台 UART 收到的整行按空白切分参数，
 * 以首个词元匹配已注册的命令表，命中后按 (缓冲区, 长度, argc, argv)
 * 调用约定回调命令处理函数；未命中打印提示。
 *
 * 参数解析规则：
 * - 以空格或制表符切分，行首尾空白忽略；
 * - set_preserve_quotes(1) 时双引号随参数原样交付（JSON 等载荷使用）；
 * - 反斜杠转义 \" 与空格，转义后反斜杠本身从参数中移除。
 *
 * 行装配在普通任务上下文完成，接收在中断上下文只做入环形缓冲，禁止阻塞。
 */

#include <stdbool.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <FreeRTOS.h>
#include <task.h>

#include "bflb_core.h"
#include "bflb_irq.h"
#include "bflb_uart.h"

#include "cli.h"
#include "ota.h"

/* 命令表容量与单行长度上限：MCU 工具注册 JSON（12 个工具）约 2 KB，
 * 单行缓冲与接收环形缓冲按 4 KB 取值，避免长行被截断。 */
#define AXK_CLI_CMD_MAX      32
#define AXK_CLI_LINE_MAX     4096
#define AXK_CLI_ARGV_MAX     16

/* 接收环形缓冲容量与单次中断取走字节数 */
#define AXK_CLI_RX_BUF_SIZE  4096
#define AXK_CLI_RX_BATCH_MAX 32

/* 接收超时值：与 SDK 中其它 UART 使用方保持一致 */
#define AXK_CLI_RTO_VALUE    0x80

/* 控制台任务栈深度（字）：栈高水位 1936/2048 字（仅用约 112 字），
 * 取 1024 字（4 KB）仍留 9 倍余量，同时为配网 AP+STA 释放 4 KB 常驻堆。 */
#define AXK_CLI_TASK_STACK_WORDS 1024

static const struct cli_command *s_cli_cmds[AXK_CLI_CMD_MAX];
static int s_cli_cmd_count;
static int s_cli_preserve_quotes;

static struct bflb_device_s *s_cli_uart;
static TaskHandle_t s_cli_task;
static uint8_t s_cli_rx_buf[AXK_CLI_RX_BUF_SIZE];
static volatile uint32_t s_cli_rx_head;
static volatile uint32_t s_cli_rx_tail;

/* 控制台行装配缓冲与参数表 */
static char s_cli_line[AXK_CLI_LINE_MAX];
static char *s_cli_argv[AXK_CLI_ARGV_MAX];

/**
 * @brief  中断服务：把 FIFO 内数据搬入环形缓冲并唤醒行处理任务。
 */
static void axk_cli_isr(int irq, void *arg)
{
    uint32_t intstatus;
    uint32_t count = 0;

    (void)irq;
    (void)arg;

    intstatus = bflb_uart_get_intstatus(s_cli_uart);
    if (intstatus & UART_INTSTS_RTO) {
        bflb_uart_int_clear(s_cli_uart, UART_INTCLR_RTO);
    }
    if (intstatus & (UART_INTSTS_RX_FIFO | UART_INTSTS_RTO)) {
        while (count < AXK_CLI_RX_BATCH_MAX && bflb_uart_rxavailable(s_cli_uart)) {
            int ch = bflb_uart_getchar(s_cli_uart);
            uint32_t next = (s_cli_rx_head + 1) % AXK_CLI_RX_BUF_SIZE;

            /* 缓冲满时丢弃最新字节，避免覆盖尚未处理的数据 */
            if (next != s_cli_rx_tail) {
                s_cli_rx_buf[s_cli_rx_head] = (uint8_t)ch;
                s_cli_rx_head = next;
            }
            count++;
        }
    }

    if (count > 0 && s_cli_task != NULL) {
        BaseType_t higher_prio_woken = pdFALSE;

        vTaskNotifyGiveFromISR(s_cli_task, &higher_prio_woken);
        portYIELD_FROM_ISR(higher_prio_woken);
    }
}

/**
 * @brief  取出一个接收字节。
 * @param  ch  输出字节
 * @return true 取到数据；false 缓冲为空
 */
static bool axk_cli_rx_get(uint8_t *ch)
{
    if (s_cli_rx_tail == s_cli_rx_head) {
        return false;
    }
    *ch = s_cli_rx_buf[s_cli_rx_tail];
    s_cli_rx_tail = (s_cli_rx_tail + 1) % AXK_CLI_RX_BUF_SIZE;
    return true;
}

/**
 * @brief  按本层规则切分参数。
 * @param  line  行缓冲（原地切分）
 * @param  argc  输出参数个数
 * @return 0 解析成功；-1 引号未闭合
 */
static int axk_cli_split(char *line, int *argc)
{
    char *read = line;
    char *write = line;
    int count = 0;
    bool in_arg = false;
    bool in_quote = false;

    while (*read != '\0') {
        char c = *read;

        if (c == '"' && (read == line || read[-1] != '\\')) {
            if (s_cli_preserve_quotes) {
                if (!in_arg) {
                    in_arg = true;
                    if (count < AXK_CLI_ARGV_MAX) {
                        s_cli_argv[count++] = write;
                    }
                }
                *write++ = c;
                in_quote = !in_quote;
            } else {
                if (!in_quote) {
                    if (!in_arg) {
                        in_arg = true;
                        if (count < AXK_CLI_ARGV_MAX) {
                            s_cli_argv[count++] = write;
                        }
                    }
                    in_quote = true;
                } else {
                    in_quote = false;
                }
            }
            read++;
            continue;
        }

        if ((c == ' ' || c == '\t') && !in_quote) {
            if (in_arg) {
                in_arg = false;
                *write++ = '\0';
            }
            read++;
            continue;
        }

        /* 转义字符：\" 与 "\ " 去转义后原样保留字符本身 */
        if (c == '\\' && read[1] != '\0' && (read[1] == '"' || read[1] == ' ')) {
            if (!in_arg) {
                in_arg = true;
                if (count < AXK_CLI_ARGV_MAX) {
                    s_cli_argv[count++] = write;
                }
            }
            *write++ = read[1];
            read += 2;
            continue;
        }

        if (!in_arg) {
            in_arg = true;
            if (count < AXK_CLI_ARGV_MAX) {
                s_cli_argv[count++] = write;
            }
        }
        *write++ = c;
        read++;
    }

    *write = '\0';
    *argc = count;

    return in_quote ? -1 : 0;
}

/**
 * @brief  执行一行命令：匹配命令名并按 (缓冲区, 长度, argc, argv) 回调。
 * @param  line  命令整行
 */
static void axk_cli_run(char *line)
{
    int argc = 0;
    int i;
    size_t len = strlen(line);

    if (len == 0) {
        return;
    }

    /* OTA 独占：串口控制台命令全部忽略，只保留日志输出；
     * 突发状况由硬件复位处理，不在此保留 reboot 例外。 */
    if (axk_ota_is_busy()) {
        printf("[CLI] OTA in progress, command ignored\r\n");
        return;
    }

    if (axk_cli_split(line, &argc) != 0) {
        printf("unclosed quote\r\n");
        return;
    }
    if (argc == 0) {
        return;
    }

    for (i = 0; i < s_cli_cmd_count; i++) {
        const struct cli_command *cmd = s_cli_cmds[i];

        if (cmd == NULL || cmd->function == NULL || cmd->name == NULL) {
            continue;
        }
        if (strcmp(cmd->name, s_cli_argv[0]) == 0) {
            cmd->function(line, (int)len, argc, s_cli_argv);
            return;
        }
    }

    printf("%s: command not found.\r\n", s_cli_argv[0]);
}

/**
 * @brief  行处理任务：装配整行并执行；退格与回车按终端习惯处理。
 */
static void axk_cli_task(void *param)
{
    uint32_t pos = 0;
    uint8_t ch;

    (void)param;

    for (;;) {
        if (!axk_cli_rx_get(&ch)) {
            ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(20));
            continue;
        }

        if (ch == '\r' || ch == '\n') {
            s_cli_line[pos] = '\0';
            if (pos > 0) {
                axk_cli_run(s_cli_line);
            }
            pos = 0;
            continue;
        }

        if (ch == 0x08 || ch == 0x7F) {
            if (pos > 0) {
                pos--;
            }
            continue;
        }

        /* 忽略其余控制字符，避免转义序列污染命令文本 */
        if (ch < 0x20) {
            continue;
        }

        if (pos < (AXK_CLI_LINE_MAX - 1)) {
            s_cli_line[pos++] = (char)ch;
        }
    }
}

/**
 * @brief  初始化控制台接收（UART 与中断）并创建行处理任务。
 */
static void axk_cli_start(void)
{
    if (s_cli_task != NULL) {
        return;
    }

    s_cli_uart = bflb_device_get_by_name("uart0");
    if (s_cli_uart == NULL) {
        return;
    }

    /* 控制台由板级初始化完成，这里只接管接收中断 */
    bflb_uart_feature_control(s_cli_uart, UART_CMD_SET_RTO_VALUE, AXK_CLI_RTO_VALUE);
    bflb_uart_int_clear(s_cli_uart, UART_INTCLR_RTO);
    bflb_irq_attach(s_cli_uart->irq_num, axk_cli_isr, NULL);
    bflb_irq_enable(s_cli_uart->irq_num);
    bflb_uart_rxint_mask(s_cli_uart, false);

    /* 栈深度按最长命令链路取值：配置查询命令在栈上组织明文、密文与十六进制
     * 输出缓冲（合计约 1 KB），512 字会溢出并破坏栈上缓冲。 */
    if (xTaskCreate(axk_cli_task, (char *)"cli", AXK_CLI_TASK_STACK_WORDS, NULL, 8,
                    &s_cli_task) != pdPASS) {
        s_cli_task = NULL;
        bflb_uart_rxint_mask(s_cli_uart, true);
    }
}

/**
 * @brief  注册控制台命令表（重复注册按名称忽略）。
 */
void aos_cli_register_commands(const struct cli_command *commands, int num_commands)
{
    int i;
    int n;

    if (commands == NULL || num_commands <= 0) {
        return;
    }

    axk_cli_start();

    for (n = 0; n < num_commands && s_cli_cmd_count < AXK_CLI_CMD_MAX; n++) {
        const struct cli_command *cmd = &commands[n];
        bool exists = false;

        for (i = 0; i < s_cli_cmd_count; i++) {
            if (s_cli_cmds[i] == cmd ||
                (s_cli_cmds[i] != NULL && cmd->name != NULL &&
                 s_cli_cmds[i]->name != NULL &&
                 strcmp(s_cli_cmds[i]->name, cmd->name) == 0)) {
                exists = true;
                break;
            }
        }
        if (!exists) {
            s_cli_cmds[s_cli_cmd_count++] = cmd;
        }
    }
}

/**
 * @brief  设置参数解析是否保留双引号。
 */
void set_preserve_quotes(int enable)
{
    s_cli_preserve_quotes = enable ? 1 : 0;
}

/* SDK 控制台格式化输出：直接写控制台，不经过 vprintf 的日志开关。 */
extern int console_vsnprintf(const char *fmt, va_list args);

/**
 * @brief  协议通道输出：供 AT 命令请求-响应使用，不受日志开关门控。
 * @param  fmt  格式串
 * @return 实际写入的字符数
 */
int printf_at(const char *fmt, ...)
{
    va_list ap;
    int ret;

    va_start(ap, fmt);
    ret = console_vsnprintf(fmt, ap);
    va_end(ap);

    return ret;
}
