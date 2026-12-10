/**
 * @file      axk_main_stub.c
 * @brief     固件入口桩
 * @author    Master-Yang
 * @date      2026-12-09
 * @version   1.0.0
 *
 * 在未启用预编译库的构建中提供最小 main()。启用预编译库时本文件不提供
 * main()，入口由链接库提供。
 */

#include "axk_hal_boot.h"
#include "app_main.h"

#ifdef AXK_OPEN_CORE_BUILD

int main(void)
{
    axk_hal_boot_init();
    return axk_app_main();
}

#endif /* AXK_OPEN_CORE_BUILD */
