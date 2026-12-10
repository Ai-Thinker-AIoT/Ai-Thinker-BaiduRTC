/**
 * @file      axk_pal_net.c
 * @brief     BL616CL 网络 PAL — lwIP BSD socket 透传。
 * @author    Master-Yang
 * @date      2026-07-21
 * @version   1.0.0
 *
 * 目标 SDK 使用 lwIP，其提供了标准 BSD socket API。
 * 此处所有函数均为轻量封装，无需进行协议转换。
 */

#include <errno.h>
#include <string.h>
#include <unistd.h>

#include <lwip/sockets.h>
#include <lwip/netdb.h>

#include "axk_pal/axk_pal_net.h"

// 创建 TCP socket 并返回其文件描述符。
axk_socket_t axk_net_socket_create(void)
{
    int fd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (fd < 0) {
        return -1;
    }
    return (axk_socket_t)fd;
}

// 以可配置的超时时间将 TCP socket 连接到远程主机。
int axk_net_connect(axk_socket_t sock, const char *host, uint16_t port,
                     uint32_t timeout_ms)
{
    struct addrinfo hints, *res;
    char port_str[8];
    int ret;

    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;

    snprintf(port_str, sizeof(port_str), "%u", port);

    ret = getaddrinfo(host, port_str, &hints, &res);
    if (ret != 0 || res == NULL) {
        return -1;
    }

    /* 设置为非阻塞模式以支持超时 */
    int flags = fcntl(sock, F_GETFL, 0);
    fcntl(sock, F_SETFL, flags | O_NONBLOCK);

    ret = connect(sock, res->ai_addr, res->ai_addrlen);
    freeaddrinfo(res);

    if (ret == 0) {
        fcntl(sock, F_SETFL, flags);
        return 0;
    }

    if (errno != EINPROGRESS) {
        fcntl(sock, F_SETFL, flags);
        return -1;
    }

    /* 带超时等待连接完成 */
    fd_set wfds;
    struct timeval tv;
    tv.tv_sec = timeout_ms / 1000;
    tv.tv_usec = (timeout_ms % 1000) * 1000;

    FD_ZERO(&wfds);
    FD_SET(sock, &wfds);

    ret = select(sock + 1, NULL, &wfds, NULL, &tv);
    fcntl(sock, F_SETFL, flags);

    if (ret <= 0) {
        return -1;
    }

    int err = 0;
    socklen_t len = sizeof(err);
    getsockopt(sock, SOL_SOCKET, SO_ERROR, &err, &len);
    if (err != 0) {
        return -1;
    }

    return 0;
}

// 通过 TCP socket 发送数据。
int axk_net_send(axk_socket_t sock, const void *data, size_t len)
{
    ssize_t sent = send(sock, data, len, 0);
    if (sent < 0) {
        return -1;
    }
    return (int)sent;
}

// 通过 TCP socket 接收数据。
int axk_net_recv(axk_socket_t sock, void *buf, size_t len)
{
    ssize_t recvd = recv(sock, buf, len, 0);
    if (recvd < 0) {
        return -1;
    }
    return (int)recvd;
}

// 关闭 TCP socket 并释放其资源。
void axk_net_close(axk_socket_t sock)
{
    close(sock);
}

// 将主机名解析为点分十进制 IPv4 地址。
int axk_net_resolve(const char *host, char *ip_out, size_t ip_size)
{
    struct addrinfo hints, *res;
    int ret;

    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;

    ret = getaddrinfo(host, NULL, &hints, &res);
    if (ret != 0 || res == NULL) {
        return -1;
    }

    struct sockaddr_in *addr = (struct sockaddr_in *)res->ai_addr;
    const char *ip = inet_ntoa(addr->sin_addr);
    strncpy(ip_out, ip, ip_size - 1);
    ip_out[ip_size - 1] = '\0';

    freeaddrinfo(res);
    return 0;
}
