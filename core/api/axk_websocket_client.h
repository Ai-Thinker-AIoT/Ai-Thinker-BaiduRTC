/**
 *  The MIT License (MIT)
 *
 *  Copyright (c) 2014 Jeremy Hahn
 *  Copyright 2019 Sony Corporation
 *
 *  Permission is hereby granted, free of charge, to any person obtaining a copy
 *  of this software and associated documentation files (the "Software"), to deal
 *  in the Software without restriction, including without limitation the rights
 *  to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 *  copies of the Software, and to permit persons to whom the Software is
 *  furnished to do so, subject to the following conditions:
 *
 *  The above copyright notice and this permission notice shall be included in
 *  all copies or substantial portions of the Software.
 *
 *  THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 *  IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 *  FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 *  AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 *  LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 *  OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 *  THE SOFTWARE.
 */

#ifndef AXK_WEBSOCKET_CLIENT_H
#define AXK_WEBSOCKET_CLIENT_H

#include <time.h>
#include <sys/time.h>
#include <strings.h>
#include <ctype.h>
#include <errno.h>
#include "sys/socket.h"
#include "netdb.h"
#include "arpa/inet.h"
#include "axk_ws_common.h"

#ifdef ENABLE_SSL
#include "axk_ws_common.h"
#endif

#ifdef ENABLE_THREADS
#include "pthread.h"
#endif

/**
 * @file      axk_websocket_client.h
 * @brief     WebSocket 客户端库接口定义。
 * @author    Master-Yang
 * @date      2026-07-21
 * @version   1.0.0
 */

/**
 * @ingroup lteiftop
 * @defgroup netwebsocket WebSocket
 * @brief WebSocket 接口
 * @{
 */

#define AXK_WS_FLAG_AUTO_RECONNECT (1 << 1)
#define AXK_WS_FLAG_PROXY (1 << 5)

#define AXK_WS_SUBPROTOCOL_MAX 2

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @defgroup websockcomstr 通用接口结构体
 * 通用接口数据结构
 * @{
 */

/** WebSocket 客户端连接描述符。 */
typedef struct _axk_websocket {
    int fd;                     /**< 套接字文件描述符；-1 表示无连接（0 为合法描述符）。 */
    int retry;                  /**< 重连尝试次数。 */
    char *uri;                  /**< 服务器 URI 字符串。 */
    uint8_t flags;              /**< 配置标志（AXK_WS_FLAG_*）。 */
    uint8_t state;              /**< 当前连接状态。 */
    uint16_t tx_fail_streak;    /**< 连续写失败帧数（完整写出一帧即清零）。 */
    uint32_t tx_blocked_ms;     /**< 当前连续失败期间的受阻累计时长（毫秒）。 */
    uint32_t last_ping_ms;      /**< 最近一次心跳 PING 的发送时刻（毫秒）。 */
    uint32_t last_pong_rtt_ms;  /**< 最近一次心跳 PONG 的往返时长（毫秒）。 */
    uint8_t  ping_pending;      /**< 已发出心跳但尚未收到应答。 */
    char *proxy_addr;           /**< 代理服务器地址。 */
    char *proxy_port;           /**< 代理服务器端口。 */
    char **headers;             /**< 自定义 HTTP 头数组。 */
    int num_headers;            /**< 自定义头数量。 */
#ifdef ENABLE_SSL
    mbedtls_ssl_context ssl;
    mbedtls_net_context ssl_net_ctx;
    mbedtls_ssl_config conf;
    mbedtls_x509_crt cacert;
    mbedtls_x509_crt clicert;
    mbedtls_pk_context pkey;
    mbedtls_entropy_context entropy;
    mbedtls_ctr_drbg_context ctr_drbg;
    mbedtls_ssl_session *session;
#endif
#ifdef ENABLE_THREADS
    pthread_t thread;           /**< 服务线程句柄。 */
    pthread_mutex_t lock;       /**< 通用互斥锁。 */
    pthread_mutex_t write_lock; /**< 写路径互斥锁。 */
#endif
    int code;                   /**< 关闭状态码。 */
    size_t subprotocol_len;     /**< 活跃子协议数量。 */
    axk_ws_subprotocol_t *subprotocol;         /**< 协商成功的子协议。 */
    axk_ws_subprotocol_t *subprotocols[AXK_WS_SUBPROTOCOL_MAX]; /**< 支持的子协议列表。 */
} axk_websocket_client_t;

/** WebSocket 服务线程的线程参数。 */
typedef struct {
    axk_websocket_client_t *socket;   /**< 客户端套接字指针。 */
    axk_ws_message_t *message;        /**< 消息缓冲区指针。 */
} axk_websocket_client_thread_args_t;

/*===========================================================================
 * 公共 API
 *===========================================================================*/

/**
 * @brief 初始化 WebSocket 上的客户端连接。
 *
 *  @param[in]  websocket        通用接口数据结构。
 *  @param[in]  subprotocols     子协议数组信息。
 *  @param[in]  subprotocol_len  子协议实际数量。
 *  @return     成功返回 0，失败返回 -1。
 *  @retval      0  成功。
 *  @retval     -1  错误（参数无效或分配失败）。
 *  @note        必须在调用任何其他 WebSocket 客户端函数之前调用。
 *  @see         axk_websocket_client_connect(), axk_websocket_client_close()
 */
int axk_websocket_client_init(axk_websocket_client_t *websocket, axk_ws_subprotocol_t **subprotocols, int subprotocol_len);

/**
 * @brief 初始化 WebSocket 上的 SSL 信息。
 *
 *  @param[in]  websocket   通用接口数据结构。
 *  @param[in]  cert_name   文件系统中的证书名。
 *  @param[in]  cli_cert    客户端证书路径（可为 NULL）。
 *  @param[in]  cli_key     客户端私钥路径（可为 NULL）。
 *  @param[in]  passphrase  私钥口令（可为 NULL）。
 *  @return     成功返回 0，失败返回 -1。
 *  @retval      0  成功。
 *  @retval     -1  错误（SSL 上下文初始化失败）。
 *  @note        仅在编译时定义了 ENABLE_SSL 时有效。
 *  @see         axk_websocket_client_ssl_set_session()
 */
int axk_websocket_client_ssl_init(axk_websocket_client_t *websocket, char *cert_name, char *cli_cert, char *cli_key, char *passphrase);

/**
 * @brief 设置要复用于 WebSocket 连接的 SSL 会话。
 *
 *  @param[in]  websocket  通用接口数据结构。
 *  @param[in]  session    已保存的 SSL 会话指针。
 *  @return     成功返回 0，失败返回 -1。
 *  @retval      0  成功。
 *  @retval     -1  错误（参数无效）。
 *  @note        启用会话恢复以降低握手开销。
 *  @see         axk_websocket_client_ssl_init()
 */
int axk_websocket_client_ssl_set_session(axk_websocket_client_t *websocket, mbedtls_ssl_session *session);

/**
 * @brief 连接 WebSocket 服务器。
 *
 *  @param[in]  websocket  通用接口数据结构（将服务器名称设置到 uri 中）。
 *  @return     成功返回 0，失败返回 -1。
 *  @retval      0  成功。
 *  @retval     -1  连接或握手失败。
 *  @note        先执行 TCP/SSL 连接，随后进行 WebSocket 握手。
 *  @see         axk_websocket_client_init(), axk_websocket_client_close()
 */
int axk_websocket_client_connect(axk_websocket_client_t *websocket);

/**
 * @brief 从 WebSocket 服务器读取报文数据。
 *
 *  @param[in]  websocket  通用接口数据结构。
 *  @return     成功时 read() 返回消息字节长度；失败返回 -1。
 *              连接结束时返回 0。
 *  @retval     >0  读取的字节数。
 *  @retval      0  连接正常关闭。
 *  @retval     -1  错误（连接丢失或协议错误）。
 *  @note        以套接字超时阻塞；内部处理 WebSocket 帧协议。
 *  @see         axk_websocket_client_write_data()
 */
int axk_websocket_client_read_data(axk_websocket_client_t *websocket);

/**
 * @brief 向 WebSocket 服务器写入报文数据。
 *
 *  @param[in]  websocket  通用接口数据结构。
 *  @param[in]  data       待发送的数据缓冲区。
 *  @param[in]  len        数据长度（字节）。
 *  @param[in]  code       WebSocket 操作码（枚举 axk_ws_opcode_e）。
 *  @return     成功时 write() 返回消息字节长度；失败返回 -1。
 *  @retval     >0  写入的字节数。
 *  @retval     -1  错误（连接丢失或写入失败）。
 *  @note        按照 RFC 6455 对数据组帧；通过 write_lock 保证线程安全。
 *  @see         axk_websocket_client_read_data()
 */
int axk_websocket_client_write_data(axk_websocket_client_t *websocket, const char *data, uint64_t len, axk_ws_opcode_t code);

/**
 * @brief 关闭到服务器的 WebSocket 会话。
 *
 *  @param[in]  websocket  通用接口数据结构。
 *  @param[in]  code       关闭码（参见 RFC6455 第 7.4 章）。
 *  @param[in]  reason     关闭原因。
 *  @return     N/A
 *  @retval     N/A
 *  @note        发送关闭帧并清理套接字/SSL 资源。
 *  @see         axk_websocket_client_connect()
 */
void axk_websocket_client_close(axk_websocket_client_t *websocket, uint16_t code, const char *reason);

/**
 * @brief 为 WebSocket 设置代理地址。
 *
 *  @param[in]  websocket   通用接口数据结构。
 *  @param[in]  proxy_addr  代理地址。
 *  @param[in]  proxy_port  代理端口。
 *  @return     N/A
 *  @retval     N/A
 *  @note        启用 HTTP CONNECT 代理；字符串在内部复制。
 *  @see         axk_websocket_client_unset_proxy()
 */
void axk_websocket_client_set_proxy(axk_websocket_client_t *websocket, char *proxy_addr, char *proxy_port);

/**
 * @brief 释放 WebSocket 的代理功能。
 *
 *  @param[in]  websocket  通用接口数据结构。
 *  @return     N/A
 *  @retval     N/A
 *  @note        清除代理配置并释放相关字符串。
 *  @see         axk_websocket_client_set_proxy()
 */
void axk_websocket_client_unset_proxy(axk_websocket_client_t *websocket);

/*===========================================================================
 * 内部 API
 *===========================================================================*/

/**
 * @brief WebSocket 客户端主服务循环。
 *
 *  @param[in]  websocket  通用接口数据结构。
 *  @return     N/A
 *  @retval     N/A
 *  @note        以线程方式运行；处理重连、读取与事件分发。
 *  @see         axk_websocket_client_listen()
 */
void axk_websocket_client_run(axk_websocket_client_t *websocket);

/**
 * @brief 监听传入的 WebSocket 消息。
 *
 *  @param[in]  websocket  通用接口数据结构。
 *  @return     N/A
 *  @retval     N/A
 *  @note        阻塞式读取循环；将解码后的消息分发给 onmessage 回调。
 *  @see         axk_websocket_client_run()
 */
void axk_websocket_client_listen(axk_websocket_client_t *websocket);

/**
 * @brief 将 WebSocket URI 解析为各组成部分。
 *
 *  @param[in]  websocket   通用接口数据结构。
 *  @param[in]  uri         完整 WebSocket URI（ws:// 或 wss://）。
 *  @param[out] hostname    输出：解析出的主机名。
 *  @param[out] port        输出：解析出的端口。
 *  @param[out] resource    输出：资源路径。
 *  @param[out] querystring 输出：查询字符串。
 *  @return     N/A
 *  @retval     N/A
 *  @note        原地修改 uri 字符串；在连接前调用。
 *  @see         axk_websocket_client_connect()
 */
void axk_websocket_client_parse_uri(axk_websocket_client_t *websocket, const char *uri, char *hostname, char *port, char *resource, char *querystring);

/**
 * @brief 处理来自服务器的 WebSocket 握手响应。
 *
 *  @param[in]  websocket           通用接口数据结构。
 *  @param[in]  handshake_response  原始 HTTP 升级响应文本。
 *  @param[in]  seckey              期望的 Sec-WebSocket-Accept 密钥。
 *  @return     成功返回 0，失败返回 -1。
 *  @retval      0  握手成功。
 *  @retval     -1  握手失败（响应无效、密钥错误或 HTTP 错误）。
 *  @note        校验 HTTP 101 状态及 Sec-WebSocket-Accept 头。
 *  @see         axk_websocket_client_read_handshake()
 */
int axk_websocket_client_handshake_handler(axk_websocket_client_t *websocket, const char *handshake_response, char *seckey);

/**
 * @brief 从服务器读取 WebSocket 握手响应。
 *
 *  @param[in]  websocket  通用接口数据结构。
 *  @param[out] seckey     输出：用于校验的 Sec-WebSocket-Accept 密钥。
 *  @param[in]  flags      握手行为标志。
 *  @return     成功返回 0，失败返回 -1。
 *  @retval      0  握手响应读取完成。
 *  @retval     -1  读取失败或超时。
 *  @note        一直读取到双重 CRLF；用于建立连接阶段。
 *  @see         axk_websocket_client_handshake_handler()
 */
int axk_websocket_client_read_handshake(axk_websocket_client_t *websocket, char *seckey, int flags);

/**
 * @brief 发送 WebSocket 控制帧。
 *
 *  @param[in]  websocket   通用接口数据结构。
 *  @param[in]  opcode      控制操作码（PING、PONG、CLOSE）。
 *  @param[in]  frame_type  用于日志的描述性名称。
 *  @param[in]  payload     负载数据（可为 NULL）。
 *  @param[in]  payload_len 负载长度。
 *  @return     成功返回 0，失败返回 -1。
 *  @retval      0  成功。
 *  @retval     -1  写入失败。
 *  @note        内部用于 PING/PONG 保活及 CLOSE 握手。
 *  @see         axk_websocket_client_write_data()
 */
int axk_websocket_client_send_control_frame(axk_websocket_client_t *websocket, axk_ws_opcode_t opcode, const char *frame_type, uint8_t *payload, int payload_len);

/**
 * @brief 为客户端到服务器的帧生成随机掩码密钥。
 *
 *  @param[out] masking_key  4 字节输出缓冲区。
 *  @return     N/A
 *  @retval     N/A
 *  @note        使用系统熵源；RFC 6455 要求客户端帧必须掩码。
 *  @see         axk_websocket_client_write_data()
 */
void axk_websocket_client_create_masking_key(uint8_t *masking_key);

/**
 * @brief 底层套接字读取封装。
 *
 *  @param[in]  websocket  通用接口数据结构。
 *  @param[out] buf        读取缓冲区。
 *  @param[in]  len        待读取的字节数。
 *  @return     读取的字节数，或错误码。
 *  @retval     >0  读取的字节数。
 *  @retval      0  连接已关闭。
 *  @retval     -1  错误。
 *  @note        定义了 ENABLE_SSL 时处理 SSL 解密。
 *  @see         axk_websocket_client_write()
 */
int axk_websocket_client_read(axk_websocket_client_t *websocket, void *buf, int len);

/**
 * @brief 底层套接字写入封装。
 *
 *  @param[in]  websocket  通用接口数据结构。
 *  @param[in]  buf        待写入的数据。
 *  @param[in]  len        待写入的字节数。
 *  @return     写入的字节数，或错误码。
 *  @retval     >0  写入的字节数。
 *  @retval     -1  错误。
 *  @note        定义了 ENABLE_SSL 时处理 SSL 加密。
 *  @see         axk_websocket_client_read()
 */
int axk_websocket_client_write(axk_websocket_client_t *websocket, void *buf, int len);

/**
 * @brief 查询发送通道是否已连续受阻到判定为不可用。
 *
 *  @param[in]  websocket  通用接口数据结构。
 *  @return     是否判定发送通道不可用。
 *  @retval     true   连续失败帧数或受阻时长达到判定阈值。
 *  @retval     false  发送通道仍可用。
 *  @note        仅做判断，不改变连接状态；收尾由连接管理方按既有顺序执行。
 *  @see         axk_websocket_client_write_data()
 */
bool axk_websocket_client_tx_stalled(const axk_websocket_client_t *websocket);

/**
 * @brief 查询心跳是否已超出应答时限。
 *
 *  @param[in]  websocket   通用接口数据结构。
 *  @param[in]  timeout_ms  心跳应答时限（毫秒）。
 *  @return     是否判定心跳丢失。
 *  @retval     true   已发出心跳且超过时限仍未收到应答。
 *  @retval     false  无待应答心跳，或应答已在时限内到达。
 *  @note        仅做判断，不改变连接状态；收尾由连接管理方按既有顺序执行。
 *  @see         axk_websocket_client_send_control_frame()
 */
bool axk_websocket_client_heartbeat_lost(const axk_websocket_client_t *websocket,
                                        uint32_t timeout_ms);

/**
 * @brief 回调：WebSocket 连接建立时调用。
 *
 *  @param[in]  websocket  通用接口数据结构。
 *  @return     N/A
 *  @retval     N/A
 *  @note        默认实现不做任何事；可重写用于事件处理。
 *  @see         axk_websocket_client_onmessage(), axk_websocket_client_onclose()
 */
void axk_websocket_client_onopen(axk_websocket_client_t *websocket);

/**
 * @brief 回调：收到 WebSocket 消息时调用。
 *
 *  @param[in]  websocket  通用接口数据结构。
 *  @param[in]  message    收到的消息（含操作码、负载、长度）。
 *  @return     N/A
 *  @retval     N/A
 *  @note        默认实现不做任何事；可重写用于应用逻辑。
 *  @see         axk_websocket_client_onopen(), axk_websocket_client_listen()
 */
void axk_websocket_client_onmessage(axk_websocket_client_t *websocket, axk_ws_message_t *message);

/**
 * @brief 回调：WebSocket 连接关闭时调用。
 *
 *  @param[in]  websocket  通用接口数据结构。
 *  @param[in]  code       关闭状态码（RFC 6455 第 7.4 节）。
 *  @param[in]  message    关闭原因字符串。
 *  @return     N/A
 *  @retval     N/A
 *  @note        默认实现不做任何事；可重写用于重连逻辑。
 *  @see         axk_websocket_client_onopen(), axk_websocket_client_onerror()
 */
void axk_websocket_client_onclose(axk_websocket_client_t *websocket, int code, const char *message);

/**
 * @brief 回调：WebSocket 出错时调用。
 *
 *  @param[in]  websocket  通用接口数据结构。
 *  @param[in]  error      人类可读的错误描述。
 *  @return     N/A
 *  @retval     N/A
 *  @note        默认实现不做任何事；可重写用于日志/告警。
 *  @see         axk_websocket_client_onclose()
 */
void axk_websocket_client_onerror(axk_websocket_client_t *websocket, const char *error);

/** @brief 代理 HTTP CONNECT 隧道的底层写入。
 *
 *  @param[in]  fd   套接字文件描述符。
 *  @param[in]  buf  待写入的数据。
 *  @param[in]  len  待写入的字节数。
 *  @return     写入的字节数，或错误码。
 *  @retval     >0  写入的字节数。
 *  @retval     -1  错误。
 *  @note        配置了代理时内部使用。
 *  @see         axk_websocket_proxy_client_handshake_handler()
 */
ssize_t axk_websocket_proxy_client_write(int fd, void *buf, int len);

/** @brief 处理代理 HTTP CONNECT 握手响应。
 *
 *  @param[in]  websocket           通用接口数据结构。
 *  @param[in]  handshake_response  原始 HTTP 代理响应文本。
 *  @return     成功返回 0，失败返回 -1。
 *  @retval      0  代理连接建立成功。
 *  @retval     -1  代理握手失败。
 *  @note        校验代理服务器返回的 HTTP 200 响应。
 *  @see         axk_websocket_proxy_client_read_handshake()
 */
int axk_websocket_proxy_client_handshake_handler(axk_websocket_client_t *websocket, const char *handshake_response);

/** @brief 读取代理 HTTP CONNECT 握手响应。
 *
 *  @param[in]  websocket  通用接口数据结构。
 *  @return     成功返回 0，失败返回 -1。
 *  @retval      0  读取完成。
 *  @retval     -1  读取失败或超时。
 *  @note        基于代理建立连接时内部使用。
 *  @see         axk_websocket_proxy_client_handshake_handler()
 */
int axk_websocket_proxy_client_read_handshake(axk_websocket_client_t *websocket);

/**@}*/

#ifdef __cplusplus
}
#endif

#endif
