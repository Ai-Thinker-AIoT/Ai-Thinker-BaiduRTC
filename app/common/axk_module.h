/**
 * @file      axk_module.h
 * @brief     应用层可插拔模块机制
 * @author    Master-Yang
 * @date      2026-08-21
 * @version   1.0.0
 *
 * 用途：MCP / AT 等产品协议模块以统一描述符接入系统，
 * 按板配置编译期裁剪（未选中的模块源码不编译、符号不存在）。
 *
 * 内存约束（资源受限目标，如 276KB RAM）：
 * - 描述符为 const，放 Flash（XIP），零 RAM；
 * - 模块表为 static const 指针数组，零动态内存；
 * - 模块内部静态数据遵循既有规则（静态 BSS 优先、malloc 仅初始化且 ≤1KB）。
 *
 * 约定：
 * - init 内完成命令注册与事件订阅（axk_event 同键去重，init 幂等）；
 * - 当前只定义 init 钩子（YAGNI）。
 */

#ifndef AXK_MODULE_H
#define AXK_MODULE_H

/* 模块描述符 */
typedef struct {
    const char *name;   /* 模块名（日志/诊断用） */
    int (*init)(void);  /* 初始化：注册命令/订阅事件（不可为 NULL） */
} axk_module_t;

/**
 * @brief  按表顺序逐个初始化模块，失败即返回。
 * @param[in]  modules 模块表（不可为 NULL）
 * @param[in]  count   模块数量
 * @return  0 全部成功；负值错误码（返回第一个失败的模块序号取负）
 */
int axk_module_init_all(const axk_module_t *const *modules, int count);

#endif /* AXK_MODULE_H */
