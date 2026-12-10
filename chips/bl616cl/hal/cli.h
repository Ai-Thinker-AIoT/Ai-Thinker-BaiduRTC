/**
 * @file      cli.h
 * @brief     BL616CL 控制台命令接口
 * @author    Master-Yang
 * @date      2026-09-15
 * @version   1.0.0
 *
 * 业务模块（AT 命令集）按本接口注册命令：命令表以 struct cli_command 描述，
 * 经 aos_cli_register_commands() 注册；框架按首个词元匹配命令名，并以
 * (缓冲区, 长度, argc, argv) 调用命令处理函数。
 *
 * 本 SDK 未提供该框架，仅在芯片层提供接口契约，实现见 axk_cli_compat.c：
 * 接口语义与调用约定由本层固定。
 */

#ifndef AXK_CLI_CONTRACT_H
#define AXK_CLI_CONTRACT_H

/* 命令表放入 .static_cli_cmds 段（静态注册标记，业务侧按既有 CLI 契约书写） */
#define STATIC_CLI_CMD_ATTRIBUTE __attribute__((used, section(".static_cli_cmds")))

/* 控制台命令描述 */
struct cli_command {
    const char *name;
    const char *help;

    void (*function)(char *pcWriteBuffer, int xWriteBufferLen, int argc, char **argv);
};

/**
 * @brief  注册控制台命令表（可按批多次注册，重复项自动忽略）。
 * @param  commands      命令表首地址
 * @param  num_commands  命令条数
 */
void aos_cli_register_commands(const struct cli_command *commands, int num_commands);

/**
 * @brief  设置参数解析是否保留双引号：置位时引号随参数一并交付（用于 JSON 等载荷）。
 * @param  enable  0 去除引号；非 0 保留引号
 */
void set_preserve_quotes(int enable);

#endif /* AXK_CLI_CONTRACT_H */
