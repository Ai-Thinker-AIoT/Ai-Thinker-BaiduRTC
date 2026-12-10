/**
 * @file      axk_module.c
 * @brief     应用层模块机制实现
 * @author    Master-Yang
 * @date      2026-08-24
 * @version   1.0.0
 *
 * 按表顺序初始化模块；失败即返回并携带模块序号（取负）。
 */

#include <stddef.h>

#include "axk_module.h"

/**
 * @brief 遍历模块表并逐个初始化。
 */
int axk_module_init_all(const axk_module_t *const *modules, int count)
{
    int i;

    if (modules == NULL || count <= 0) {
        return -1;
    }
    for (i = 0; i < count; i++) {
        if (modules[i] == NULL || modules[i]->name == NULL ||
            modules[i]->init == NULL) {
            return -(i + 1);
        }
        if (modules[i]->init() != 0) {
            return -(i + 1);
        }
    }
    return 0;
}
