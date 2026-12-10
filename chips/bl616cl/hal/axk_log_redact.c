/**
 * @file      axk_log_redact.c
 * @brief     BL616CL 调试日志敏感信息屏蔽。
 * @author    Master-Yang
 * @date      2026-11-13
 * @version   1.0.0
 *
 * 预编译 macsw 库在 WiFi 连接完成后会自动调用 mm_sec_keydump()，把 Keyram
 * 中的 128 位会话密钥、BSSID 和 MAC 打印到控制台。产品日志不输出密钥，
 * 链接期通过 --wrap=mm_sec_keydump 把该符号重定向到本文件；空实现不改变
 * 密钥安装与帧收发的任何行为，只去掉日志输出。
 */

/**
 * @brief 替换 mm_sec_keydump() 的空实现。
 * @note  由链接器 --wrap 机制调用，函数名不可改名。
 */
void __wrap_mm_sec_keydump(void)
{
}
