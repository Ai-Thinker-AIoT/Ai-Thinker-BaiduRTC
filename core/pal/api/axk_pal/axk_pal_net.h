/**
 * @file      axk_pal_net.h
 * @brief     网络（BSD 套接字）访问平台抽象层。
 * @author    Master-Yang
 * @date      2026-07-21
 * @version   1.0.0
 */

#ifndef AXK_PAL_NET_H
#define AXK_PAL_NET_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef int axk_socket_t;

/** @brief 创建 TCP 套接字并返回其描述符。
 *
 *  @return     成功返回套接字描述符，失败返回 -1。
 *  @retval     >=0  套接字描述符。
 *  @retval     -1   失败（资源不足）。
 *  @note       N/A。
 *  @see        axk_net_close()
 */
axk_socket_t axk_net_socket_create(void);

/** @brief 以超时方式将 TCP 套接字连接到远端主机。
 *
 *  @param[in] sock       套接字描述符。
 *  @param[in] host       主机名或 IP 地址（以空字符结尾的字符串）。
 *  @param[in] port       远端端口号。
 *  @param[in] timeout_ms 连接超时（毫秒）。
 *  @return     返回操作状态。
 *  @retval     0    连接建立成功。
 *  @retval     -1   失败（超时、DNS 错误或套接字错误）。
 *  @note       N/A。
 *  @see        axk_net_resolve()
 */
int axk_net_connect(axk_socket_t sock, const char *host, uint16_t port,
                     uint32_t timeout_ms);

/** @brief 通过 TCP 套接字发送数据。
 *
 *  @param[in] sock  套接字描述符。
 *  @param[in] data  待发送的数据缓冲区指针。
 *  @param[in] len   待发送的字节数。
 *  @return     已发送的字节数，出错返回 -1。
 *  @retval     >=0  成功发送的字节数。
 *  @retval     -1   失败（套接字错误或远端断开）。
 *  @note       可能发送少于请求的字节数。
 *  @see        axk_net_recv()
 */
int axk_net_send(axk_socket_t sock, const void *data, size_t len);

/** @brief 从 TCP 套接字接收数据。
 *
 *  @param[in]  sock  套接字描述符。
 *  @param[out] buf   接收缓冲区。
 *  @param[in]  len   最大接收字节数。
 *  @return     接收的字节数；对端关闭返回 0；出错返回 -1。
 *  @retval     >=0  接收的字节数。
 *  @retval     0    对端已关闭连接。
 *  @retval     -1   失败（套接字错误）。
 *  @note       N/A。
 *  @see        axk_net_send()
 */
int axk_net_recv(axk_socket_t sock, void *buf, size_t len);

/** @brief 关闭 TCP 套接字并释放其资源。
 *
 *  @param[in] sock  套接字描述符。
 *  @return     N/A。
 *  @retval     N/A。
 *  @note       N/A。
 *  @see        axk_net_socket_create()
 */
void axk_net_close(axk_socket_t sock);

/** @brief 将主机名解析为点分十进制 IPv4 地址。
 *
 *  @param[in]  host     待解析的主机名或 IP 地址。
 *  @param[out] ip_out   IP 字符串输出缓冲区。
 *  @param[in]  ip_size  输出缓冲区大小。
 *  @return     返回操作状态。
 *  @retval     0    解析成功。
 *  @retval     -1   失败（DNS 错误或主机名无效）。
 *  @note       N/A。
 *  @see        axk_net_connect()
 */
int axk_net_resolve(const char *host, char *ip_out, size_t ip_size);

#ifdef __cplusplus
}
#endif

#endif /* AXK_PAL_NET_H */
