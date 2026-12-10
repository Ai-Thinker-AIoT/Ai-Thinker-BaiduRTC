/**
 * @file      axk_websocket_client.c
 * @brief     WebSocket 客户端库实现（分片重组、SSL、读写）。
 * @author    Master-Yang
 * @date      2026-07-21
 * @version   1.0.0
 *
 * 基于 cwebsocket 开源库，面向嵌入式平台适配。
 *
 * The MIT License (MIT)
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

#include "axk_websocket_client.h"
#include "axk_config.h"
#include "axk_pal/axk_pal.h"

/* 分片重组缓冲区大小、握手总等待上限与发送受阻阈值：默认值见
 * core/api/axk_config.h，可由芯片档案 chips/<chip>/config/axk_resource_cfg.h 覆写 */
static uint8_t  *s_axk_frag_buf    = NULL;   /* 分片累积缓冲区 */
static size_t    s_axk_frag_len    = 0;      /* 当前已累积字节数 */

static axk_ws_opcode_t    s_axk_frag_opcode = 0;      /* 首帧操作码（TEXT/BIN） */

// 初始化 WebSocket 客户端结构体与子协议。
int axk_websocket_client_init(axk_websocket_client_t *websocket, axk_ws_subprotocol_t **subprotocols, int subprotocol_len) {
    if (subprotocol_len > AXK_WS_SUBPROTOCOL_MAX)
        return -1;
    /* 无连接以 -1 表示：部分平台的套接字描述符从 0 开始分配，
     * 若以 0 作"未连接"标记会与首个合法描述符混淆 */
    websocket->fd = -1;
    websocket->retry = 0;
    websocket->uri = '\0';
    websocket->flags = 0;
    websocket->state = AXK_WS_STATE_CLOSED;
    websocket->proxy_addr = NULL;
    websocket->proxy_port = NULL;
    websocket->headers = NULL;
    websocket->num_headers = 0;
    websocket->subprotocol_len = subprotocol_len;
    int i;
    for(i=0; i<subprotocol_len; i++) {
        AXK_WS_DEBUG("client_init: loading subprotocol %s\n", subprotocols[i]->name);

        websocket->subprotocols[i] = subprotocols[i];
    }
    websocket->subprotocol = websocket->subprotocols[0];
    return 0;
}

void axk_websocket_client_set_proxy(axk_websocket_client_t *websocket, char *proxy_addr, char *proxy_port)
{
    if (strlen(proxy_addr) > 0 && strlen(proxy_port) > 0){
        websocket->flags |= AXK_WS_FLAG_PROXY;
        websocket->proxy_addr = proxy_addr;
        websocket->proxy_port = proxy_port;
    }else {
        AXK_WS_DEBUG("client_set_proxy: invalid proxy_addr\n");
    }
}
void axk_websocket_client_unset_proxy(axk_websocket_client_t *websocket)
{
    if (websocket->flags & AXK_WS_FLAG_PROXY){
        websocket->proxy_addr = NULL;
        websocket->proxy_port = NULL;
        websocket->flags |= ~AXK_WS_FLAG_PROXY;
    }
}

void axk_websocket_client_parse_uri(axk_websocket_client_t *websocket, const char *uri,
        char *hostname, char *port, char *resource, char *querystring) {

    /* 所有字段都带宽度限制：URL 来自运行时参数，无界 %[ 会在异常 URL 上写穿
     * 栈缓冲（参数解密异常时 hostname 可能被写到满 100 字节，端口变乱码）。 */
    if(sscanf(uri, "ws://%99[^:]:%5[^/]%255[^?]%1499s", hostname, port, resource, querystring) == 4) {
        return;
    }
    else if(sscanf(uri, "ws://%99[^:]:%5[^/]%255s", hostname, port, resource) == 3) {
        strcpy(querystring, "");
        return;
    }
    else if(sscanf(uri, "ws://%99[^:]:%5[^/]%255s", hostname, port, resource) == 2) {
        strncpy(resource, "/", strlen("/") + 1);
        strcpy(querystring, "");
        return;
    }
    /* 无端口形式：地址形如 ws://host/path?query，必须按 '?' 拆分路径与查询串，
     * 否则整串查询参数写进 resource 会被截断，握手请求行不完整。 */
    else if(sscanf(uri, "ws://%99[^/?]%255[^?]%1499s", hostname, resource, querystring) == 3) {
        strncpy(port, "80", strlen("80") + 1);
        return;
    }
    else if(sscanf(uri, "ws://%99[^/]%255s", hostname, resource) == 2) {
        strncpy(port, "80", strlen("80") + 1);
        strcpy(querystring, "");
        return;
    }
    else if(sscanf(uri, "ws://%99[^/]", hostname) == 1) {
        strncpy(port, "80", strlen("80") + 1);
        strncpy(resource, "/", strlen("/") + 1);
        strcpy(querystring, "");
        return;
    }
#ifdef ENABLE_SSL
    else if(sscanf(uri, "wss://%99[^:]:%5[^/]%255[^?]%1499s", hostname, port, resource, querystring) == 4) {
        websocket->flags |= AXK_WS_FLAG_SSL;
        return;
    }
    else if(sscanf(uri, "wss://%99[^:]:%5[^/]%255s", hostname, port, resource) == 3) {
        strcpy(querystring, "");
        websocket->flags |= AXK_WS_FLAG_SSL;
        return;
    }
    else if(sscanf(uri, "wss://%99[^:]:%5[^/]%255s", hostname, port, resource) == 2) {
        strncpy(resource, "/", strlen("/") + 1);
        strcpy(querystring, "");
        websocket->flags |= AXK_WS_FLAG_SSL;
        return;
    }
    else if(sscanf(uri, "wss://%99[^/?]%255[^?]%1499s", hostname, resource, querystring) == 3) {
        strncpy(port, "443", strlen("443") + 1);
        websocket->flags |= AXK_WS_FLAG_SSL;
        return;
    }
    else if(sscanf(uri, "wss://%99[^/]%255s", hostname, resource) == 2) {
        strncpy(port, "443", strlen("443") + 1);
        strcpy(querystring, "");
        websocket->flags |= AXK_WS_FLAG_SSL;
        return;
    }
    else if(sscanf(uri, "wss://%99[^/]", hostname) == 1) {
        strncpy(port, "443", strlen("443") + 1);
        strncpy(resource, "/", strlen("/") + 1);
        strcpy(querystring, "");
        websocket->flags |= AXK_WS_FLAG_SSL;
        return;
    }
#endif
    else if(strstr(uri, "wss://") != NULL) {
        AXK_WS_DEBUG("client_parse_uri: recompile with SSL support to use a secure connection");
        // exit(1);
        return ;
    }
    else {
        AXK_WS_DEBUG("client_parse_uri: invalid websocket URL : %s\n", uri);
        // exit(1);
        return ;
    }
}


int axk_websocket_client_ssl_init(axk_websocket_client_t *websocket, char *cert_name, char *cli_cert, char *cli_key, char *passphrase) {
#ifdef ENABLE_SSL
    int ret= 0;

    AXK_WS_DEBUG("client_connect: using secure (SSL) connection\n");

    mbedtls_net_init( &websocket->ssl_net_ctx );
    mbedtls_ssl_init( &websocket->ssl );
    mbedtls_ssl_config_init( &websocket->conf );
    mbedtls_x509_crt_init( &websocket->cacert );
    mbedtls_ctr_drbg_init( &websocket->ctr_drbg );
    mbedtls_entropy_init( &websocket->entropy );

    if( ( ret = mbedtls_ctr_drbg_seed( &websocket->ctr_drbg, mbedtls_entropy_func,
                                                           &websocket->entropy,
                               (const unsigned char *) "ssl_client1",
                               strlen( "ssl_client1" ) ) ) != 0 )
    {
        AXK_WS_DEBUG(" failed\n    ! mbedtls_ctr_drbg_seed returned %d\n", ret );
            return -1;
    }

    if (cert_name != NULL)
    {
        ret = mbedtls_x509_crt_parse_file( &websocket->cacert, cert_name );
        if( ret != 0 )
        {
            AXK_WS_DEBUG("nothing file = -0x%x\n", -ret);
            return -1;
        }
    }

    if( ( ret = mbedtls_ssl_config_defaults( &websocket->conf,
                    MBEDTLS_SSL_IS_CLIENT,
                    MBEDTLS_SSL_TRANSPORT_STREAM,
                    MBEDTLS_SSL_PRESET_DEFAULT ) ) != 0 )
    {
        AXK_WS_DEBUG(" failed\n    ! mbedtls_ssl_config_defaults returned -0x%x\n\n", ret );
        return -1;
    }

    /* OPTIONAL 并非最优安全配置，
     * 但在这个简化示例中可提升互操作性 */
        mbedtls_ssl_conf_authmode( &websocket->conf, MBEDTLS_SSL_VERIFY_OPTIONAL );
        mbedtls_ssl_conf_ca_chain( &websocket->conf, &websocket->cacert, NULL );
        mbedtls_ssl_conf_rng( &websocket->conf, mbedtls_ctr_drbg_random, &websocket->ctr_drbg );

    if (cli_cert != NULL && cli_key != NULL){
        ret = mbedtls_x509_crt_parse_file(&websocket->clicert, cli_cert);
        if (ret == 0) {
            ret = mbedtls_pk_parse_keyfile(&websocket->pkey, cli_key, passphrase);
            if (ret != 0) {
                AXK_WS_DEBUG("Private Key not found\n");
                return -1;
            }
        } else {
            AXK_WS_DEBUG("Client certificate not found\n");
            return -1;
        }
        mbedtls_ssl_conf_own_cert(&websocket->conf, &websocket->clicert, &websocket->pkey);
    }
    

    return ret;
#else
    return -1;
#endif
}

/* 有界建连：非阻塞 connect + select 等可写，超时或失败都留一行日志后返回 false。
 * 阻塞 connect 无守护时，对端不可达的 SYN 重传会静默拖十几秒。 */
static bool axk_ws_connect_bounded(int fd, const struct sockaddr *addr, socklen_t addrlen,
                                   const char *host)
{
#if AXK_WS_CONNECT_BLOCKING
    int rc;

    /* 阻塞连接：BL602 的 LWIP 端口对非阻塞 connect（fcntl O_NONBLOCK + select）
     * 返回 errno=88（ENOSYS/ENOTSOCK），而 OTA 的阻塞 connect 正常。
     * 最坏等待由 LWIP 的 TCP 重传上限决定（对端不可达约 18 s）。 */
    rc = connect(fd, addr, addrlen);
    if (rc != 0) {
        AXK_LOGI("[WebSocket] connect failed: %s (errno=%d)\r\n", host, errno);
        printf("[BAIDU-RTC] ws connect %s failed, errno=%d\r\n", host, errno);
        return false;
    }
    return true;
#else
    int flags = fcntl(fd, F_GETFL, 0);
    int rc;

    (void)fcntl(fd, F_SETFL, flags | O_NONBLOCK);
    rc = connect(fd, addr, addrlen);
    if (rc != 0 && errno == EINPROGRESS) {
        fd_set wfds;
        struct timeval tv;
        int sel;

        FD_ZERO(&wfds);
        FD_SET(fd, &wfds);
        tv.tv_sec  = AXK_WS_CONNECT_TIMEOUT_MS / 1000;
        tv.tv_usec = (AXK_WS_CONNECT_TIMEOUT_MS % 1000) * 1000;
        sel = select(fd + 1, NULL, &wfds, NULL, &tv);
        if (sel > 0) {
            int so_error = 0;
            socklen_t elen = sizeof(so_error);

            rc = (getsockopt(fd, SOL_SOCKET, SO_ERROR, &so_error, &elen) == 0
                  && so_error == 0) ? 0 : -1;
            if (rc != 0) {
                AXK_LOGI("[WebSocket] connect failed: %s (so_error=%d)\r\n", host, so_error);
                printf("[BAIDU-RTC] ws connect %s failed, so_error=%d\r\n", host, so_error);
            }
        } else {
            AXK_LOGI("[WebSocket] connect timeout %d ms: %s\r\n",
                     (int)AXK_WS_CONNECT_TIMEOUT_MS, host);
            printf("[BAIDU-RTC] ws connect timeout %d ms: %s\r\n",
                   (int)AXK_WS_CONNECT_TIMEOUT_MS, host);
            rc = -1;
        }
    } else if (rc != 0) {
        AXK_LOGI("[WebSocket] connect failed: %s (errno=%d)\r\n", host, errno);
        printf("[BAIDU-RTC] ws connect %s failed, errno=%d\r\n", host, errno);
    }
    (void)fcntl(fd, F_SETFL, flags);   /* 恢复原阻塞模式：后续读写依赖阻塞 + 套接字超时 */
    return (rc == 0);
#endif
}

// 连接 WebSocket 服务器，包含握手与可选 SSL。
int axk_websocket_client_connect(axk_websocket_client_t *websocket) {
//    AXK_LOGI("[WebSocket] Connecting to: %s\r\n", websocket->uri);

    if(websocket->state & AXK_WS_STATE_CONNECTED) {
        AXK_LOGI("[WebSocket] Error: socket already connected\r\n");
        return -1;
    }

    if(websocket->state & AXK_WS_STATE_CONNECTING) {
        AXK_LOGI("[WebSocket] Error: socket already connecting\r\n");
        return -1;
    }

    if(websocket->state & AXK_WS_STATE_OPEN) {
        AXK_LOGI("[WebSocket] Error: socket already open\r\n");
        return -1;
    }

#ifdef ENABLE_THREADS
    if(pthread_mutex_init(&websocket->lock, NULL) != 0) {
        syslog(LOG_ERR, "axk_websocket_client_connect: unable to initialize websocket mutex: %s\n", strerror(errno));
        axk_websocket_client_onerror(websocket, strerror(errno));
        return -1;
    }
    if(pthread_mutex_init(&websocket->write_lock, NULL) != 0) {
        syslog(LOG_ERR, "axk_websocket_client_connect: unable to initialize websocket write mutex: %s\n", strerror(errno));
        axk_websocket_client_onerror(websocket, strerror(errno));
        return -1;
    }
    pthread_mutex_lock(&websocket->lock);
    websocket->state = AXK_WS_STATE_CONNECTING;
    pthread_mutex_unlock(&websocket->lock);
#else
    websocket->state = AXK_WS_STATE_CONNECTING;
#endif
#ifdef ENABLE_SSL
    uint32_t flags;
    int ret;
#endif
    char hostname[100];
    char port[6];
    char resource[256];
    char querystring[1500];

    memset(hostname, 0, 100);
    memset(port, 0, 6);
    memset(resource, 0, 256);
    memset(querystring, 0, sizeof(querystring));

    axk_websocket_client_parse_uri(websocket, websocket->uri, hostname, port, resource, querystring);
    //AXK_LOGI("[WebSocket] Parsed URI - host: %s, port: %s, resource: %s\r\n", hostname, port, resource);
    if (hostname[0] == 0 ||
        port[0] == 0) {
        printf("[BAIDU-RTC] ws uri parse failed\r\n");
        return -1;
    }
    AXK_WS_DEBUG ("client_connect: hostname=%s, port=%s, resource=%s, querystring=%s, secure=%i\n",
            hostname, port, resource, querystring, (websocket->flags & AXK_WS_FLAG_SSL));

    // 内存优化：改用堆内存而非栈缓冲区
    char *handshake = malloc(AXK_WS_HANDSHAKE_BUFFER_MAX+1);
    if(handshake == NULL) {
        AXK_WS_DEBUG("client_connect: failed to allocate handshake buffer");
        printf("[BAIDU-RTC] ws handshake alloc failed\r\n");
        return -1;
    }
    struct addrinfo hints, *servinfo;
    time_t Tick0 = 0;
    // time(&Tick0);

    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;

    srand(Tick0);
    char nonce[16];
    static const char alphanum[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVXYZabcdefghijklmnopqrstuvwxyz";
    int i;
    for(i = 0; i < 16; i++) {
        nonce[i] = alphanum[rand() % 61];
    }
    char *seckey = axk_ws_base64_encode((const unsigned char *)nonce, sizeof(nonce));
    snprintf(handshake, AXK_WS_HANDSHAKE_BUFFER_MAX,
              "GET %s%s HTTP/1.1\r\n"
              "Host: %s:%s\r\n"
              "Upgrade: websocket\r\n"
              "Connection: Upgrade\r\n"
              "Sec-WebSocket-Key: %s\r\n"
              "Sec-WebSocket-Version: 13\r\n"
              ,resource, querystring, hostname, port, seckey);

    if((websocket->headers != NULL) && (websocket->num_headers > 0)) {
        for(i = 0; i < websocket->num_headers; i++) {
            strncat(handshake, websocket->headers[i], (AXK_WS_HANDSHAKE_BUFFER_MAX - strlen(handshake)));
            strncat(handshake, "\r\n", (AXK_WS_HANDSHAKE_BUFFER_MAX - strlen(handshake)));
        }
    }

    if(websocket->subprotocol_len > 0) {
        strncat(handshake, "Sec-WebSocket-Protocol: ", (AXK_WS_HANDSHAKE_BUFFER_MAX - strlen(handshake)));
        for(i=0; i<websocket->subprotocol_len; i++) {
            strncat(handshake, websocket->subprotocols[i]->name, (AXK_WS_HANDSHAKE_BUFFER_MAX - strlen(handshake)));
            if(i<websocket->subprotocol_len) {
                strncat(handshake, " ", (AXK_WS_HANDSHAKE_BUFFER_MAX - strlen(handshake)));
            }
            else {
                strncat(handshake, "\r\n", (AXK_WS_HANDSHAKE_BUFFER_MAX - strlen(handshake)));
            }
        }
        strncat(handshake, "\r\n", (AXK_WS_HANDSHAKE_BUFFER_MAX - strlen(handshake)));
    }

    strncat(handshake, "\r\n", (AXK_WS_HANDSHAKE_BUFFER_MAX - strlen(handshake)));
    if(websocket->flags & AXK_WS_FLAG_SSL) {
#ifdef ENABLE_SSL
        AXK_LOGI("[WebSocket] Setting up SSL...\r\n");
        if( ( ret = mbedtls_ssl_setup( &websocket->ssl, &websocket->conf ) ) != 0 )
        {
            AXK_LOGI("[WebSocket] Error: mbedtls_ssl_setup returned -0x%x\r\n", -ret);
            goto fail;
        }
        AXK_LOGI("[WebSocket] SSL setup done\r\n");
        if( ( ret = mbedtls_ssl_set_hostname( &websocket->ssl, hostname ) ) != 0 )
        {
            AXK_LOGI("[WebSocket] Error: mbedtls_ssl_set_hostname returned -0x%x\r\n", -ret);
            goto fail;
        }
        AXK_LOGI("[WebSocket] Hostname set: %s\r\n", hostname);
        mbedtls_ssl_conf_read_timeout( &websocket->conf, 10000); /* 10 秒超时 */
        if(websocket->flags & AXK_WS_FLAG_PROXY) {
            /*  SSL 开 / 代理开
                连接代理服务器后，发送非加密的 CONNECT 命令。
            */
            if( ( ret = mbedtls_net_connect( &websocket->ssl_net_ctx, websocket->proxy_addr,
                                             websocket->proxy_port, MBEDTLS_NET_PROTO_TCP ) ) != 0 )
            {
                AXK_LOGI("[WebSocket] Error: mbedtls_net_connect proxy returned %d\r\n", ret);
                goto fail;
            }
        if(websocket->flags & AXK_WS_FLAG_PROXY) {
            char *proxy_connect = malloc(AXK_WS_HANDSHAKE_BUFFER_MAX);
            if(proxy_connect == NULL) {
                AXK_LOGI("[WebSocket] Error: failed to allocate proxy_connect buffer\r\n");
                free(handshake);
                return -1;
            }
            
            snprintf(proxy_connect, AXK_WS_HANDSHAKE_BUFFER_MAX,
                      "CONNECT %s:%s HTTP/1.1\r\n"
                      "Host: %s\r\n"
                      , hostname, port, hostname);
            strncat(proxy_connect, "\r\n", (AXK_WS_HANDSHAKE_BUFFER_MAX - strlen(proxy_connect)));
            if(write(websocket->ssl_net_ctx.fd, proxy_connect, strlen(proxy_connect)) == -1) {
                AXK_LOGI("[WebSocket] Error: proxy_client_write failed\r\n");
                free(proxy_connect);
                goto fail;
            }
            if(axk_websocket_client_read_handshake(websocket, seckey, websocket->flags) == -1) {
                AXK_LOGI("[WebSocket] Error: proxy_client_read_handshake failed\r\n");
                free(proxy_connect);
                goto fail;
            }
            free(proxy_connect);
        }
        }else{
            /*  SSL 开 / 代理关
                直接连接 WebSocket 服务器。
            */
            AXK_LOGI("[WebSocket] Connecting to %s:%s...\r\n", hostname, port);
            if( ( ret = mbedtls_net_connect( &websocket->ssl_net_ctx, hostname,
                                             port, MBEDTLS_NET_PROTO_TCP ) ) != 0 )
            {
                AXK_LOGI("[WebSocket] Error: mbedtls_net_connect returned %d\r\n", ret);
                goto fail;
            }
            AXK_LOGI("[WebSocket] TCP connected\r\n");
        }
            
        mbedtls_ssl_set_bio( &websocket->ssl, &websocket->ssl_net_ctx, mbedtls_net_send, mbedtls_net_recv, mbedtls_net_recv_timeout );
        if (websocket->session != NULL) {
            AXK_LOGI("[WebSocket] Restoring SSL session\r\n");
            mbedtls_ssl_set_session(&websocket->ssl, websocket->session);
        }
        AXK_LOGI("[WebSocket] Starting SSL handshake...\r\n");
        while( ( ret = mbedtls_ssl_handshake( &websocket->ssl ) ) != 0 )
        {
            if( ret != MBEDTLS_ERR_SSL_WANT_READ && ret != MBEDTLS_ERR_SSL_WANT_WRITE )
            {
                AXK_LOGI("[WebSocket] Error: mbedtls_ssl_handshake returned -0x%x\r\n", -ret);
                goto fail;
            }
        }
        AXK_LOGI("[WebSocket] SSL handshake completed\r\n");
        websocket->fd = websocket->ssl_net_ctx.fd;

        /* 实际场景中，ret != 0 时可能需要立即终止连接 */
        if( ( flags = mbedtls_ssl_get_verify_result( &websocket->ssl ) ) != 0 )
        {
            char vrfy_buf[512];

            mbedtls_x509_crt_verify_info( vrfy_buf, sizeof( vrfy_buf ), "  ! ", flags );
            AXK_LOGI("[WebSocket] Certificate verification warning: %s\r\n", vrfy_buf);
        }
        else
            AXK_LOGI("[WebSocket] Certificate verified OK\r\n");
#endif
    }else {
        if(websocket->flags & AXK_WS_FLAG_PROXY) {
            if(getaddrinfo(websocket->proxy_addr, websocket->proxy_port, &hints, &servinfo) != 0 ) {
                printf("[BAIDU-RTC] ws proxy dns failed: %s:%s\r\n",
                       websocket->proxy_addr, websocket->proxy_port);
                freeaddrinfo(servinfo);
                const char *errmsg = "invalid hostname or IP";
                AXK_WS_DEBUG("client_proxy_connect: %s", websocket->proxy_addr);
                axk_websocket_client_onerror(websocket, errmsg);
                goto fail;
            } 
        }else {
            if(getaddrinfo(hostname, port, &hints, &servinfo) != 0 ) {
                printf("[BAIDU-RTC] ws dns failed: %s:%s\r\n", hostname, port);
                freeaddrinfo(servinfo);
                const char *errmsg = "invalid hostname or IP";
                AXK_WS_DEBUG("client_non_proxy_connect: %s", errmsg);
                axk_websocket_client_onerror(websocket, errmsg);
                goto fail;
            }
        }

        int connected = 0;
        struct addrinfo *ai = NULL;

        /* 逐个尝试 getaddrinfo 返回的地址：域名多 A 记录时，首个地址不可达
         * 不应让整个重连失败。每个地址仍受 axk_ws_connect_bounded 的超时约束。 */
        for (ai = servinfo; ai != NULL; ai = ai->ai_next) {
            websocket->fd = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
            if(websocket->fd < 0) {
                printf("[BAIDU-RTC] ws socket failed errno=%d\r\n", errno);
                continue;
            }
            if (axk_ws_connect_bounded(websocket->fd, ai->ai_addr,
                                       ai->ai_addrlen, hostname)) {
                connected = 1;
                break;
            }
            close(websocket->fd);
            websocket->fd = -1;
        }
        freeaddrinfo(servinfo);

        if (!connected) {
            websocket->state = AXK_WS_STATE_CLOSED;
            goto fail;
        }

        int optval = 1;
        if(setsockopt(websocket->fd, SOL_SOCKET, SO_KEEPALIVE, &optval, sizeof optval) == -1) {
    //        axk_websocket_client_onerror(websocket, strerror(errno));
            goto fail;
        }
        struct timeval tv;
        tv.tv_sec  =  5;  /* 5 秒超时 */
        tv.tv_usec =  0;

        if(setsockopt(websocket->fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(struct timeval)) == -1) {
    //        axk_websocket_client_onerror(websocket, strerror(errno));
            goto fail;
        }

        if(setsockopt(websocket->fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(struct timeval)) == -1) {
            goto fail;
        }

        if(websocket->flags & AXK_WS_FLAG_PROXY) {
            /*  SSL 关 / 代理开
                连接代理服务器后，发送 CONNECT 命令。
            */
            char *proxy_connect = malloc(AXK_WS_HANDSHAKE_BUFFER_MAX);
            if(proxy_connect == NULL) {
                AXK_WS_DEBUG("proxy_client_write: failed to allocate proxy_connect buffer\n");
                goto fail;
            }
            
            snprintf(proxy_connect, AXK_WS_HANDSHAKE_BUFFER_MAX,
                      "CONNECT %s:%s HTTP/1.1\r\n"
                      "Host: %s\r\n"
                      , hostname, port, hostname);
            strncat(proxy_connect, "\r\n", (AXK_WS_HANDSHAKE_BUFFER_MAX - strlen(proxy_connect)));
            if(write(websocket->fd, proxy_connect, strlen(proxy_connect)) == -1) {
                AXK_WS_DEBUG("proxy_client_write: NG\n");
                free(proxy_connect);
                goto fail;
            }
            if(axk_websocket_client_read_handshake(websocket, seckey, websocket->flags) == -1) {
                AXK_WS_DEBUG("proxy_client_read_handshake: %s\n", seckey);
                free(proxy_connect);
                goto fail;
            }
            free(proxy_connect);
        }
    }

#ifdef ENABLE_THREADS
    pthread_mutex_lock(&websocket->lock);
    websocket->state = AXK_WS_STATE_CONNECTED;
    pthread_mutex_unlock(&websocket->lock);
#else
    websocket->state = AXK_WS_STATE_CONNECTED;
#endif
    AXK_LOGI("[WebSocket] Sending WebSocket handshake...\r\n");
    if(axk_websocket_client_write(websocket, handshake, strlen(handshake)) == -1) {
        AXK_LOGI("[WebSocket] Error: Failed to send handshake\r\n");
        goto fail;
    }
    AXK_LOGI("[WebSocket] Handshake sent, waiting for response...\r\n");
    if(axk_websocket_client_read_handshake(websocket, seckey, 0) == -1) {
        AXK_LOGI("[WebSocket] Error: Handshake response failed\r\n");
        goto fail;
    }
    AXK_LOGI("[WebSocket] Handshake completed successfully\r\n");

    free(seckey);
    free(handshake);  // 释放堆内存
    /* 新连接的心跳状态从零开始：旧连接遗留的待应答心跳不能影响本次判定 */
    websocket->last_ping_ms = 0;
    websocket->last_pong_rtt_ms = 0;
    websocket->ping_pending = 0;
#ifdef ENABLE_THREADS
    pthread_mutex_lock(&websocket->lock);
    websocket->state = AXK_WS_STATE_OPEN;
    pthread_mutex_unlock(&websocket->lock);
#else
    websocket->state = AXK_WS_STATE_OPEN;
#endif

    axk_websocket_client_onopen(websocket);

    return 0;
fail:
    AXK_LOGI("[WebSocket] Connection failed, cleaning up...\r\n");
    free(seckey);
    free(handshake);  // 释放堆内存
    axk_websocket_client_close(websocket, 1009, "connect failed");
    return -1;
}

int axk_websocket_client_handshake_handler(axk_websocket_client_t *websocket, const char *handshake_response, char *seckey) {
    uint8_t flags = 0;
    AXK_LOGI("[WebSocket] Handshake response:\r\n%s\r\n", handshake_response);
    char *ptr = NULL, *token = NULL;
    for(token = strtok((char *)handshake_response, "\r\n"); token != NULL; token = strtok(NULL, "\r\n")) {
        if(*token == 'H' && *(token+1) == 'T' && *(token+2) == 'T' && *(token+3) == 'P') {
            ptr = strchr(token, ' ');
            ptr = strchr(ptr+1, ' ');
            *ptr = '\0';
            AXK_LOGI("[WebSocket] HTTP status line: %s\r\n", token);
            if(strcmp(token, "HTTP/1.1 101") != 0 && strcmp(token, "HTTP/1.0 101") != 0) {
                AXK_LOGI("[WebSocket] Error: Expected 101 status, got: %s\r\n", token);
                axk_websocket_client_onerror(websocket, "axk_websocket_client_handshake_handler: invalid HTTP status response code");
                return -1;
            }
        } else {
            ptr = strchr(token, ' ');
            if(ptr == NULL) {
                AXK_WS_DEBUG("client_handshake_handler: invalid HTTP header sent: %s\n", token);
                axk_websocket_client_onerror(websocket, "invalid HTTP header sent");
                return -1;
            }
            *ptr = '\0';
            if(strcasecmp(token, "Upgrade:") == 0) {

                if(strncasecmp(ptr+1, "websocket", strlen("websocket") -1) != 0) {
                    axk_websocket_client_onerror(websocket, "axk_websocket_client_handshake_handler: invalid HTTP upgrade header");
                    return -1;
                }
                flags |= AXK_WS_HANDSHAKE_HAS_UPGRADE;
            }
            if(strcasecmp(token, "Connection:") == 0) {
                if(strncasecmp(ptr+1, "upgrade", strlen("upgrade") -1) != 0) {
                    axk_websocket_client_onerror(websocket, "axk_websocket_client_handshake_handler: invalid HTTP connection header");
                    return -1;
                }
                flags |= AXK_WS_HANDSHAKE_HAS_CONNECTION;
            }
            if(strcasecmp(token, "Sec-WebSocket-Protocol:") == 0) {
                int i;
                for(i=0; i<websocket->subprotocol_len; i++) {
                    if(strncasecmp(ptr+1, websocket->subprotocols[i]->name, strlen(websocket->subprotocols[i]->name) -1) == 0) {
                        websocket->subprotocol = websocket->subprotocols[i];
                        AXK_WS_DEBUG("client_handshake_handler: setting subprotocol to %s\n", websocket->subprotocol->name);
                    }
                }
            }
            if(strcasecmp(token, "Sec-WebSocket-Accept:") == 0) {
                char* response = axk_ws_create_key_challenge_response(seckey);
                if(strncmp(ptr+1, response, strlen(response) -1) != 0) {
                    //free(seckey);
                    if(websocket->subprotocol->onerror != NULL) {
                        char errmsg[255];
                        snprintf(errmsg,255, "axk_websocket_client_handshake_handler: Sec-WebSocket-Accept header does not match computed sha1/base64 response. expected=%s, actual=%s", response, ptr+1);
                        axk_websocket_client_onerror(websocket, errmsg);
                    }
                    free(response);
                    return -1;
                }
                free(response);
                //free(seckey);
                flags |= AXK_WS_HANDSHAKE_HAS_ACCEPT;
            }
        }
    }
    if(((flags & AXK_WS_HANDSHAKE_HAS_UPGRADE) == 0) || ((flags & AXK_WS_HANDSHAKE_HAS_CONNECTION) == 0) ||
                ((flags & AXK_WS_HANDSHAKE_HAS_ACCEPT) == 0)) {
        axk_websocket_client_close(websocket, 1002, "invalid websocket HTTP headers");
        return -1;
    }
    AXK_WS_DEBUG("client_handshake_handler: handshake successful\n");
    return 0;
}

int axk_websocket_client_read_handshake(axk_websocket_client_t *websocket, char *seckey, int flags) {

    int byte, tmplen = 0;
    uint32_t bytes_read = 0;
    uint32_t start_ms = axk_task_get_tick_ms();
    // 内存优化：改用堆内存而非栈缓冲区
    uint8_t *data = malloc(AXK_WS_HANDSHAKE_BUFFER_MAX);
    if(data == NULL) {
        AXK_WS_DEBUG("client_read_handshake: failed to allocate data buffer");
        return -1;
    }
    memset(data, 0, AXK_WS_HANDSHAKE_BUFFER_MAX);

    while(bytes_read <= AXK_WS_HANDSHAKE_BUFFER_MAX) {

        byte = axk_websocket_client_read(websocket, data+bytes_read, 1);

        if(byte == 0) {
            free(data);
            return -1;
        }
        if(byte == -1) {
            if (errno == EAGAIN) {
                /* 读超时不计为失败，但整段握手受总时限约束：
                 * 服务器不回应时按连接失败返回，交由上层重试 */
                if((uint32_t)(axk_task_get_tick_ms() - start_ms) >=
                   AXK_WS_HANDSHAKE_TIMEOUT_MS) {
                    AXK_LOGI("[WebSocket] Error: Handshake response timeout\r\n");
                    free(data);
                    return -1;
                }
                continue;
            }
            AXK_WS_DEBUG("client_read_handshake: %s", strerror(errno));
//            axk_websocket_client_onerror(websocket, strerror(errno));
            free(data);
            return -1;
        }
        if(bytes_read == AXK_WS_HANDSHAKE_BUFFER_MAX) {
            AXK_WS_DEBUG("client_read_handshake: handshake response too large. AXK_WS_HANDSHAKE_BUFFER_MAX = %i bytes.", AXK_WS_HANDSHAKE_BUFFER_MAX);
            axk_websocket_client_onerror(websocket, "handshake response too large");
            free(data);
            return -1;
        }
        if((data[bytes_read] == '\n' && data[bytes_read-1] == '\r' && data[bytes_read-2] == '\n' && data[bytes_read-3] == '\r')) {
            break;
        }
        bytes_read++;
    }

    tmplen = bytes_read - 3;
    char *buf = malloc(tmplen+1);
    if(buf == NULL) {
        free(data);
        return -1;
    }
    memcpy(buf, data, tmplen);
    buf[tmplen] = '\0';
    
    int ret;
    if(flags & AXK_WS_FLAG_PROXY) {
        ret = axk_websocket_proxy_client_handshake_handler(websocket, buf);
    } else {
        ret = axk_websocket_client_handshake_handler(websocket, buf, seckey);
    }
    free(buf);
    free(data);
    return ret;
}

int axk_websocket_proxy_client_handshake_handler(axk_websocket_client_t *websocket, const char *handshake_response) {
    uint8_t flags = 0;
    AXK_WS_DEBUG("proxy_client_handshake_handler: handshake response: \n%s\n", handshake_response);
    char *ptr = NULL, *token = NULL;
    
    /*
        The response code from the proxy server allows only 200.
    */
    for(token = strtok((char *)handshake_response, "\r\n"); token != NULL; token = strtok(NULL, "\r\n")) {
        if(*token == 'H' && *(token+1) == 'T' && *(token+2) == 'T' && *(token+3) == 'P') {
            ptr = strchr(token, ' ');
            ptr = strchr(ptr+1, ' ');
            *ptr = '\0';
             if((websocket->flags & AXK_WS_FLAG_PROXY) && (strcmp(token, "HTTP/1.1 200") == 0 || strcmp(token, "HTTP/1.0 200") == 0)) {
                AXK_WS_DEBUG("client_handshake_handler: proxy handshake successful\n");
                return 0;
            }
        } else {
            ptr = strchr(token, ' ');
            if(ptr == NULL) {
                AXK_WS_DEBUG("client_handshake_handler: invalid HTTP header sent: %s\n", token);
                axk_websocket_client_onerror(websocket, "invalid HTTP header sent");
                return -1;
            }
            *ptr = '\0';
        }
    }
    if(((flags & AXK_WS_HANDSHAKE_HAS_UPGRADE) == 0) || ((flags & AXK_WS_HANDSHAKE_HAS_CONNECTION) == 0) ||
                ((flags & AXK_WS_HANDSHAKE_HAS_ACCEPT) == 0)) {
        axk_websocket_client_close(websocket, 1002, "invalid websocket HTTP headers");
        return -1;
    }
    AXK_WS_DEBUG("client_handshake_handler: handshake successful\n");
    return 0;
}

void axk_websocket_client_listen(axk_websocket_client_t *websocket) {
    while(websocket->state & AXK_WS_STATE_OPEN) {
        AXK_WS_DEBUG("client_listen: calling axk_websocket_client_read_data");
        axk_websocket_client_read_data(websocket);
    }
    AXK_WS_DEBUG("client_listen: shutting down");
}

#ifdef ENABLE_THREADS
void *axk_websocket_client_onmessage_thread(void *ptr) {
    axk_websocket_client_thread_args_t *args = (axk_websocket_client_thread_args_t *)ptr;
    axk_websocket_client_onmessage(args->socket, args->message);
    //free(args->message->payload);
    free(args->message);
    free(ptr);
    return NULL;
}
#endif

// 发送 WebSocket 控制帧（AXK_WS_OP_PING/AXK_WS_OP_PONG/AXK_WS_OP_CLOSE）。
int axk_websocket_client_send_control_frame(axk_websocket_client_t *websocket, axk_ws_opcode_t code, const char *frame_type, uint8_t *payload, int payload_len) {
    if(websocket->fd < 0) return -1;
    ssize_t bytes_written;
    int header_len = 6;
    int frame_len = header_len + payload_len;
    uint8_t control_frame[frame_len];
    memset(control_frame, 0, frame_len);
    uint8_t masking_key[4];
    axk_websocket_client_create_masking_key(masking_key);
    control_frame[0] = (code | 0x80);
    control_frame[1] = (payload_len | 0x80);
    control_frame[2] = masking_key[0];
    control_frame[3] = masking_key[1];
    control_frame[4] = masking_key[2];
    control_frame[5] = masking_key[3];
    if(code & AXK_WS_OP_CLOSE) {
        if(payload_len >= 2) {
           if(payload_len > 2) {
              int i;
              for(i=0; i<payload_len; i++) {
                  control_frame[header_len+i] = (payload[i] ^ masking_key[i % 4]) & 0xff;
              }
              AXK_WS_DEBUG("client_send_control_frame: opcode=%#04x, frame_type=%s, payload_len=%i, payload=%s\n",
                      code, frame_type, payload_len, payload + 2);
           }
           else {
                AXK_WS_DEBUG("client_send_control_frame: opcode=%#04x, frame_type=%s, payload_len=%i, payload=(null)\n",
                        code, frame_type, payload_len);
           }
        }
        else {
            AXK_WS_DEBUG("client_send_control_frame: opcode=%#04x, frame_type=%s, payload_len=%i, payload=(null)\n",
                    code, frame_type, payload_len);
        }
    }
    else {
        int i;
        for(i=0; i<payload_len; i++) {
            control_frame[header_len+i] = (payload[i] ^ masking_key[i % 4]) & 0xff;
        }
    }
    if(code == AXK_WS_OP_PING) {
        /* 记录发送时刻作为往返计时起点；待应答标记在写出成功后建立 */
        websocket->last_ping_ms = axk_task_get_tick_ms();
    }
    bytes_written = axk_websocket_client_write(websocket, control_frame, frame_len);
    if(bytes_written == 0) {
        AXK_WS_DEBUG("client_send_control_frame: remote host closed the connection\n");
        return 0;
    }
    else if(bytes_written == -1) {
        AXK_WS_DEBUG("client_send_control_frame: error sending control frame\n");
//        axk_websocket_client_onerror(websocket, strerror(errno));
        return -1;
    }
    else {
        if(code == AXK_WS_OP_PING) {
            websocket->ping_pending = 1;
        }
        AXK_WS_DEBUG("client_send_control_frame: wrote %zd byte\n", bytes_written);
    }
    return bytes_written;
}

// 读取并分发收到的 WebSocket 帧，支持分片重组。
int axk_websocket_client_read_data(axk_websocket_client_t *websocket) {

    int header_length = 2, bytes_read = 0;
    uint64_t payload_length = 0;

    /* 收帧缓冲为静态分配：不占栈、不占堆，避免每帧在堆上分配大块内存 */
    static uint8_t data_static[AXK_WS_DATA_BUFFER_MAX];
    uint8_t *data = data_static;
    memset(data, 0, AXK_WS_DATA_BUFFER_MAX);

    axk_ws_frame_t frame;
    memset(&frame, 0, sizeof(frame));

    uint64_t frame_size = header_length;
    int mask_offset = 0;  /* 每帧重置（移到 while 外层，防止跨迭代被清掉） */
    while(bytes_read < frame_size && (websocket->state & AXK_WS_STATE_OPEN)) {

        if(bytes_read >= AXK_WS_DATA_BUFFER_MAX) {
            /* 跳过超大帧，不关闭连接 */
            return 0;
        }

        /* 优化：头部阶段逐字节读取（触发偏移量检查），负载阶段批量读取 */
        int to_read;
        if (bytes_read >= header_length) {
            to_read = frame_size - bytes_read;
            if (to_read > AXK_WS_DATA_BUFFER_MAX - bytes_read)
                to_read = AXK_WS_DATA_BUFFER_MAX - bytes_read;
        } else {
            to_read = 1;
        }
        ssize_t byte = axk_websocket_client_read(websocket, data+bytes_read, to_read);

        if(byte == 0) {
           char *errmsg = "server closed the connection";
           axk_websocket_client_onerror(websocket, errmsg);
           axk_websocket_client_close(websocket, 1006, errmsg);
           return -1;
        }
        if(byte == -1) {
//           syslog(LOG_ERR, "axk_websocket_client_read_data: error reading frame: %s", strerror(errno));
//           axk_websocket_client_onerror(websocket, strerror(errno));
           return -1;
        }
        bytes_read += byte;  /* 批量读取一次可能消耗多个字节 */

        if(bytes_read == 2) {

           frame.fin = (data[0] & 0x80) == 0x80 ? 1 : 0;
           frame.rsv1 = (data[0] & 0x40) == 0x40 ? 1 : 0;
           frame.rsv2 = (data[0] & 0x20) == 0x20 ? 1 : 0;
           frame.rsv3 = (data[0] & 0x10) == 0x10 ? 1 : 0;
           frame.opcode = (data[0] & 0x7F);
           frame.mask = data[1] & 0x80;
           frame.payload_len = (data[1] & 0x7F);

           if(frame.mask == 1) {
               /* 服务器偶尔发送带掩码的帧，头部需增加 4 字节掩码密钥 */
               mask_offset = 4;
               header_length += 4;
               frame_size = header_length + payload_length;
           }

           payload_length = frame.payload_len;
           /* 预先把扩展长度字节计入 header_length，防止批量读取跳过解析 */
           if (frame.payload_len == 126) header_length += 2;
           if (frame.payload_len == 127) header_length += 8;
           frame_size = header_length + payload_length;
        }

        /* mask=1 时，扩展长度位于掩码密钥之后，偏移量 +4 */
        if(frame.payload_len == 126 && bytes_read == 2 + mask_offset + 2) {

            /* header_length 已在 L859 预增加，此处不要再 += 2 */

            uint16_t extended_payload_length = 0;
            int ext_off = 2 + mask_offset;
            extended_payload_length |= ((uint8_t) data[ext_off]) << 8;
            extended_payload_length |= ((uint8_t) data[ext_off + 1]) << 0;

            payload_length = extended_payload_length;
            frame_size = header_length + payload_length;
        }
        else if(frame.payload_len == 127 && bytes_read == 2 + mask_offset + 8) {

            /* header_length 已在 L860 预增加，此处不要再 += 6 */

            uint64_t extended_payload_length = 0;
            int ext_off = 2 + mask_offset;
            extended_payload_length |= ((uint64_t) data[ext_off]) << 56;
            extended_payload_length |= ((uint64_t) data[ext_off + 1]) << 48;
            extended_payload_length |= ((uint64_t) data[ext_off + 2]) << 40;
            extended_payload_length |= ((uint64_t) data[ext_off + 3]) << 32;
            extended_payload_length |= ((uint64_t) data[ext_off + 4]) << 24;
            extended_payload_length |= ((uint64_t) data[ext_off + 5]) << 16;
            extended_payload_length |= ((uint64_t) data[ext_off + 6]) << 8;
            extended_payload_length |= ((uint64_t) data[ext_off + 7]) << 0;

            payload_length = extended_payload_length;
            frame_size = header_length + payload_length;
        }
    }

    if(frame.opcode == AXK_WS_OP_TEXT) {
        if(!frame.fin) {
            /* FIN=0：分片首帧——开始累积 */
            AXK_LOGI("[cws] FRAG-TEXT begin, pl=%llu\r\n",
                   (unsigned long long)payload_length);
            s_axk_frag_len = 0;  /* 丢弃可能过期的旧分片 */
            if (s_axk_frag_buf == NULL) {
                s_axk_frag_buf = malloc(AXK_WS_FRAG_BUF_SIZE);
                if (!s_axk_frag_buf) {
                    AXK_LOGI("[cws] ERROR: s_axk_frag_buf alloc failed (free heap may be fragmented)\r\n");
                    s_axk_frag_len = 0;
                    return 0;  /* 不终止读取任务，优雅降级 */
                }
            }
            if (payload_length > AXK_WS_FRAG_BUF_SIZE) {
                AXK_LOGI("[cws] ERROR: fragment too large %llu > %d\r\n",
                       (unsigned long long)payload_length, AXK_WS_FRAG_BUF_SIZE);
                return 0;
            }
            memcpy(s_axk_frag_buf, &data[header_length], payload_length);
            s_axk_frag_len = payload_length;
            s_axk_frag_opcode = AXK_WS_OP_TEXT;
            return 0;
        }
        /* FIN=1：完整帧——常规路径 */
        if (s_axk_frag_len > 0) {
            AXK_LOGI("[cws] WARN: clearing incomplete frag (%zu bytes)\r\n", s_axk_frag_len);
            s_axk_frag_len = 0;
        }

        /* 文本消息通常很小（JSON 控制消息）：小消息用栈缓冲，
         * 大消息仍走堆分配，避免占用过多栈空间。 */
        if (payload_length < 512) {
            uint8_t payload_stack[payload_length + 1];
            memcpy(payload_stack, &data[header_length], payload_length);
            payload_stack[payload_length] = '\0';

            size_t utf8_code_points = 0;
            if(axk_utf8_count_code_points(payload_stack, &utf8_code_points)) {
                AXK_LOGI("[cws] WARN: utf8 malformed (len=%lld), "
                       "delivering anyway\r\n", payload_length);
            }

            AXK_WS_DEBUG("client_read_data: received %lld byte text payload (stack): %s", payload_length, payload_stack);

            if(websocket->subprotocol != NULL && websocket->subprotocol->onmessage != NULL) {
                axk_ws_message_t message = {0};
                message.opcode = frame.opcode;
                message.payload_len = payload_length;
                message.payload = (char *)payload_stack;
                axk_websocket_client_onmessage(websocket, &message);
            }
            return bytes_read;
        }

        /* 大消息仍使用 malloc（如 AT 指令响应等，罕见路径） */
        char *payload = malloc(sizeof(char) * (payload_length+1));
        if(payload == NULL) {
            AXK_WS_DEBUG("client_read_data: payload out of memory");
            axk_websocket_client_close(websocket, 1009, "out of memory");
            return -1;
        }
        memcpy(payload, &data[header_length], payload_length);
        payload[payload_length] = '\0';

        size_t utf8_code_points = 0;
        if(axk_utf8_count_code_points((uint8_t *)payload, &utf8_code_points)) {
            AXK_LOGI("[cws] WARN: utf8 malformed (len=%lld), "
                   "delivering anyway\r\n", payload_length);
        }

        AXK_WS_DEBUG("client_read_data: received %lld byte text payload (heap): %s", payload_length, payload);

        if(websocket->subprotocol != NULL && websocket->subprotocol->onmessage != NULL) {
            axk_ws_message_t message = {0};
            message.opcode = frame.opcode;
            message.payload_len = payload_length;
            message.payload = payload;
            axk_websocket_client_onmessage(websocket, &message);
        }

        free(payload);
        return bytes_read;
    }
    else if(frame.opcode == AXK_WS_OP_BINARY) {
        if(!frame.fin) {
            /* FIN=0：分片首帧——开始累积 */
            AXK_LOGI("[cws] FRAG-BIN begin, pl=%llu\r\n",
                   (unsigned long long)payload_length);
            s_axk_frag_len = 0;
            if (s_axk_frag_buf == NULL) {
                s_axk_frag_buf = malloc(AXK_WS_FRAG_BUF_SIZE);
                if (!s_axk_frag_buf) {
                    AXK_LOGI("[cws] ERROR: s_axk_frag_buf alloc failed (free heap may be fragmented)\r\n");
                    s_axk_frag_len = 0;
                    return 0;  /* 不终止读取任务，优雅降级 */
                }
            }
            if (payload_length > AXK_WS_FRAG_BUF_SIZE) {
                AXK_LOGI("[cws] ERROR: fragment too large %llu > %d\r\n",
                       (unsigned long long)payload_length, AXK_WS_FRAG_BUF_SIZE);
                return 0;
            }
            memcpy(s_axk_frag_buf, &data[header_length], payload_length);
            s_axk_frag_len = payload_length;
            s_axk_frag_opcode = AXK_WS_OP_BINARY;
            return 0;
        }
        /* FIN=1：完整帧——常规路径 */
        if (s_axk_frag_len > 0) {
            AXK_LOGI("[cws] WARN: clearing incomplete frag (%zu bytes)\r\n", s_axk_frag_len);
            s_axk_frag_len = 0;
        }

        AXK_WS_DEBUG("client_read_data: received BINARY payload. bytes=%lld\n", payload_length);

        /* 二进制音频帧不超过 1KB，直接使用栈缓冲接收，避免堆碎片 */
        if (payload_length > 1024) {
            AXK_WS_DEBUG("client_read_data: binary payload too large: %lld", payload_length);
            return -1;
        }
        uint8_t payload_stack[payload_length];
        memcpy(payload_stack, &data[header_length], payload_length);

        if(websocket->subprotocol->onmessage != NULL) {
            axk_ws_message_t message;
            message.opcode = frame.opcode;
            message.payload_len = payload_length;
            message.payload = (char *)payload_stack;
            axk_websocket_client_onmessage(websocket, &message);
        }
        return bytes_read;
    }
    else if(frame.opcode == AXK_WS_OP_CONTINUATION) {
        if (s_axk_frag_len == 0 || s_axk_frag_buf == NULL) {
            /* 孤立的 AXK_WS_OP_CONTINUATION（前面没有分片首帧）→ 连接已丢失，返回错误 */
            AXK_LOGI("[cws] WARN: orphaned AXK_WS_OP_CONTINUATION, connection lost\r\n");
            return -1;
        }
        if (s_axk_frag_len + payload_length > AXK_WS_FRAG_BUF_SIZE) {
            AXK_LOGI("[cws] ERROR: fragment overflow %zu+%llu > %d, discarding\r\n",
                   s_axk_frag_len, (unsigned long long)payload_length, AXK_WS_FRAG_BUF_SIZE);
            s_axk_frag_len = 0;
            return 0;
        }
        memcpy(s_axk_frag_buf + s_axk_frag_len, &data[header_length], payload_length);
        s_axk_frag_len += payload_length;

        if(frame.fin) {
            /* FIN=1：分片结束——投递重组后的完整消息 */
            AXK_LOGI("[cws] FRAG assembled: opcode=%d len=%zu\r\n",
                   s_axk_frag_opcode, s_axk_frag_len);
            if(websocket->subprotocol && websocket->subprotocol->onmessage) {
                axk_ws_message_t msg;
                msg.opcode = s_axk_frag_opcode;
                msg.payload_len = s_axk_frag_len;
                msg.payload = (char *)s_axk_frag_buf;
                axk_websocket_client_onmessage(websocket, &msg);
            }
            s_axk_frag_len = 0;
            /* 分片重组完成即释放缓冲，避免堆内存常驻 */
            free(s_axk_frag_buf);
            s_axk_frag_buf = NULL;
        }
        return 0;
    }
    else if(frame.opcode == AXK_WS_OP_PING) {
        if(frame.fin == 0) {
            /* 服务器偶尔发送 FIN=0 的 AXK_WS_OP_PING，仍回复 AXK_WS_OP_PONG 防止服务器超时（与 Mongoose 对齐） */
            AXK_LOGI("[cws] AXK_WS_OP_PING fin=0, replying AXK_WS_OP_PONG anyway\r\n");
        }
        if(frame.payload_len > 125) {
            /* 服务器偶尔发送大控制帧，忽略而非断开连接 */
            AXK_LOGI("[cws] WARN: large control frame ignored\r\n");
            return 0;
        }
        AXK_WS_DEBUG("client_read_data: received AXK_WS_OP_PING control frame");
        uint8_t payload[payload_length];
        memcpy(payload, &data[header_length], payload_length);
        return axk_websocket_client_send_control_frame(websocket, AXK_WS_OP_PONG, "AXK_WS_OP_PONG", payload, payload_length);
    }
    else if(frame.opcode == AXK_WS_OP_PONG) {
        /* 记录心跳往返时长，供链路质量观测使用 */
        websocket->last_pong_rtt_ms =
            axk_task_get_tick_ms() - websocket->last_ping_ms;
        websocket->ping_pending = 0;
        AXK_WS_DEBUG("client_read_data: received AXK_WS_OP_PONG control frame");
        return 0;
    }
    else if(frame.opcode == AXK_WS_OP_CLOSE) {
        /* 清理任何残留的分片缓冲区 */
        if (s_axk_frag_len > 0) {
            AXK_LOGI("[cws] clearing s_axk_frag_buf on AXK_WS_OP_CLOSE (%zu bytes)\r\n", s_axk_frag_len);
            s_axk_frag_len = 0;
            free(s_axk_frag_buf);
            s_axk_frag_buf = NULL;
        }
        if(frame.payload_len > 125) {
            axk_websocket_client_close(websocket, 1002, "control frames must not exceed 125 bytes");
            return -1;
        }
        int code = 0;
        if(payload_length > 2) {
           code = (data[header_length] << 8) + (data[header_length+1]);
           header_length += 2;
           payload_length -= 2;
        }
        uint8_t payload[payload_length+1];
        memcpy(payload, &data[header_length], (payload_length) * sizeof(uint8_t));
        payload[payload_length] = '\0';
        AXK_WS_DEBUG("client_read_data: received AXK_WS_OP_CLOSE control frame. payload_length=%lld, code=%i, reason=%s", payload_length, code, payload);
        axk_websocket_client_close(websocket, code, NULL);
        return 0;
    }

    /* 测试服务器在中断期间会发送保留操作码，静默跳过而不关闭连接 */
    return 0;
}

void axk_websocket_client_create_masking_key(uint8_t *masking_key) {
    uint32_t mask_bit;
    time_t Tick0 = 0;

    // time(&Tick0);
    srand(Tick0);
    mask_bit = rand();
    memcpy(masking_key, &mask_bit, 4);
}

// 向服务器写入带掩码的 WebSocket 帧。
int axk_websocket_client_write_data(axk_websocket_client_t *websocket, const char *data, uint64_t payload_len, axk_ws_opcode_t code) {

    if((websocket->state & AXK_WS_STATE_OPEN) == 0) {
        AXK_WS_DEBUG("client_write_data: websocket closed");
        axk_websocket_client_onerror(websocket, "websocket closed");
        return -1;
    }

    uint32_t header_length = 6 + (payload_len > 125 ? 2 : 0) + (payload_len > 0xffff ? 6 : 0);
    uint8_t masking_key[4];
    uint8_t header[header_length];
    int bytes_written;

    axk_websocket_client_create_masking_key(masking_key);
    header[0] = (code | 0x80);

    if(payload_len <= 125) {

        header[1] = (payload_len | 0x80);
        header[2] = masking_key[0];
        header[3] = masking_key[1];
        header[4] = masking_key[2];
        header[5] = masking_key[3];
    }
    else if(payload_len > 125 && payload_len <= 0xffff) { // 125 && 65535

        uint16_t len16 = htons(payload_len);
        header[1] = (126 | 0x80);
        memcpy(header+2, &len16, 2);
        header[4] = masking_key[0];
        header[5] = masking_key[1];
        header[6] = masking_key[2];
        header[7] = masking_key[3];
    }
    else if(payload_len > 0xffff && payload_len <= 0xffffffffffffffffLL) {  // 65535 && 18446744073709551615

        char len64[8] = AXK_WS_HTONL64(payload_len);
        header[1] = (127 | 0x80);
        memcpy(header+2, len64, 8);
        header[10] = masking_key[0];
        header[11] = masking_key[1];
        header[12] = masking_key[2];
        header[13] = masking_key[3];
    }
    else {
        AXK_WS_DEBUG("client_write_data: frame too large");
        axk_websocket_client_close(websocket, 1009, "frame too large");
        return -1;
    }

    int frame_length = header_length + payload_len;
    char framebuf[frame_length];
    memset(framebuf, 0, frame_length);
    memcpy(framebuf, header, header_length);
    memcpy(&framebuf[header_length], data, payload_len);

    int i;
    for(i=0; i<payload_len; i++) {
        framebuf[header_length+i] ^= masking_key[i % 4] & 0xff;
    }

    bytes_written = axk_websocket_client_write(websocket, framebuf, frame_length);

    if(bytes_written == -1) {
        AXK_WS_DEBUG("client_write_data: error: %d", bytes_written);
//        axk_websocket_client_onerror(websocket, strerror(errno));
        return -1;
    }

    AXK_WS_DEBUG("client_write_data: bytes_written=%zu, frame_length=%i, payload_len=%lld, payload=%s\n",
            bytes_written, frame_length, (long long)payload_len, data);

    return bytes_written;
}

// 关闭 WebSocket 连接并释放资源。
void axk_websocket_client_close(axk_websocket_client_t *websocket, uint16_t code, const char *message) {
    int code32 = 0;
    /* 记录进入 close 时的状态：TCP 建连失败时状态已被置为 CLOSED，此时 TLS
     * 从未建立，不能走 mbedtls 收尾，否则会卡在 close_notify。 */
    uint8_t state_at_entry = websocket->state;

    if(state_at_entry == 0) {
        return;
    }

#ifdef ENABLE_SSL
    if((websocket->state & AXK_WS_STATE_OPEN) != 0) {
#else
    if((websocket->state & AXK_WS_STATE_OPEN) != 0 && websocket->fd >= 0) {
#endif

#ifdef ENABLE_THREADS
        pthread_mutex_lock(&websocket->lock);
        websocket->state = AXK_WS_STATE_CLOSING;
        pthread_mutex_unlock(&websocket->lock);
#else
        websocket->state = AXK_WS_STATE_CLOSING;
#endif

        AXK_WS_DEBUG("client_close: code=%i, message=%s\n", code, message);

        if(code > 0) {
            code = code ? htons(code) : htons(1005);
            int message_len = (message == NULL) ? 0 : strlen(message);
            uint8_t close_frame[message_len+2];
            close_frame[0] = code & 0xFF;
            close_frame[1] = (code >> 8);
            code32 = (close_frame[0] << 8) + (close_frame[1]);
            int i;
            for(i=0; i<message_len; i++) {
                close_frame[i+2] = message[i];
            }
            axk_websocket_client_send_control_frame(websocket, AXK_WS_OP_CLOSE, "AXK_WS_OP_CLOSE", close_frame, message_len+2);
        }
        else {
            axk_websocket_client_send_control_frame(websocket, AXK_WS_OP_CLOSE, "AXK_WS_OP_CLOSE", NULL, 0);
        }
    }

#ifdef ENABLE_SSL
    if((websocket->flags & AXK_WS_FLAG_SSL) &&
       (state_at_entry & (AXK_WS_STATE_CONNECTED | AXK_WS_STATE_OPEN | AXK_WS_STATE_CLOSING))) {
        AXK_WS_DEBUG("ssl_client_close: code=%i, message=%s\n", code, message);

        mbedtls_ssl_close_notify( &websocket->ssl );

        mbedtls_net_free( &websocket->ssl_net_ctx );
        mbedtls_x509_crt_free( &websocket->cacert );
        mbedtls_ssl_free( &websocket->ssl );
        mbedtls_ssl_config_free( &websocket->conf );
        mbedtls_ctr_drbg_free( &websocket->ctr_drbg );
        mbedtls_entropy_free( &websocket->entropy );
    }else {
#endif
        if(websocket->fd >= 0) {
            if(shutdown(websocket->fd, SHUT_WR) == -1) {
                AXK_WS_DEBUG("axk_websocket_client_close: unable to shutdown websocket: %s", strerror(errno));
            }
            char buf[1];
            while(read(websocket->fd, buf, 1) > 0) { buf[0] = '\0'; }
            if(close(websocket->fd) == -1) {
                AXK_WS_DEBUG("axk_websocket_client_close: error closing websocket: %s\n", strerror(errno));
            }
        }
#ifdef ENABLE_SSL
    }
#endif
    axk_websocket_client_onclose(websocket, code32, message);

    websocket->fd = -1;

#ifdef ENABLE_THREADS
    pthread_mutex_lock(&websocket->lock);
    websocket->state = AXK_WS_STATE_CLOSED;
    pthread_mutex_unlock(&websocket->lock);
    pthread_cancel(websocket->thread);
#else
    websocket->state = AXK_WS_STATE_CLOSED;
#endif

    websocket->state = 0;

    if(websocket->flags & AXK_WS_FLAG_AUTO_RECONNECT) {
        axk_websocket_client_connect(websocket);
    }
}

ssize_t axk_websocket_client_read(axk_websocket_client_t *websocket, void *buf, int len) {
#ifdef ENABLE_SSL
    if (websocket->flags & AXK_WS_FLAG_SSL) {
        int ret = mbedtls_ssl_read(&websocket->ssl, buf, len );
        if ( ret == MBEDTLS_ERR_SSL_TIMEOUT ) {
            errno = EAGAIN;
            return -1;
        } else if ( ret < 0 ) {
            AXK_WS_DEBUG("axk_websocket_client_read: error websocket: %X\n", -ret);
            errno = EIO;
            return -1;
        } else {
            return ret;
        }
    } else {
        return read(websocket->fd, buf, len);
    }
#else
    return read(websocket->fd, buf, len);
#endif
}

ssize_t axk_websocket_client_write(axk_websocket_client_t *websocket, void *buf, int len) {
    ssize_t total = 0;
    uint32_t start_ms = axk_task_get_tick_ms();

#ifdef ENABLE_THREADS
    pthread_mutex_lock(&websocket->write_lock);
#endif

    /* 发送缓冲暂满时单次写入只发出部分字节，若直接返回会截断当前帧，
     * 使后续字节流整体错位（服务器按协议错误断开）。此处补齐剩余字节，
     * 超过总时限才判定写入失败。 */
    while(total < len) {
        ssize_t bytes_written;
        uint32_t blocked_ms;

#ifdef ENABLE_SSL
        bytes_written = (websocket->flags & AXK_WS_FLAG_SSL) ?
                mbedtls_ssl_write(&websocket->ssl,
                                  (uint8_t *)buf + total, len - (int)total) :
                write(websocket->fd, (char *)buf + total,
                      len - (int)total);
#else
        bytes_written = write(websocket->fd, (char *)buf + total,
                              len - (int)total);
#endif
        if(bytes_written > 0) {
            total += bytes_written;
            continue;
        }
        blocked_ms = (uint32_t)(axk_task_get_tick_ms() - start_ms);
        if(bytes_written == 0 ||
           (bytes_written == -1 && (errno == EAGAIN || errno == EWOULDBLOCK))) {
            if(blocked_ms < AXK_WS_WRITE_TIMEOUT_MS) {
                continue;
            }
            AXK_LOGI("[WebSocket] Error: write timeout, %d/%d bytes sent\r\n",
                     (int)total, len);
        }
        else {
            AXK_LOGI("[WebSocket] Error: write failed: %s\r\n",
                     strerror(errno));
        }

        /* 部分写出的帧已使服务端字节流错位，这一帧无法补救，直接判定发送
         * 通道不可用；完全未写出的帧按失败次数与受阻时长累计判定。 */
        if(total > 0) {
            websocket->tx_fail_streak = AXK_WS_TX_FAIL_STREAK_MAX;
            websocket->tx_blocked_ms = AXK_WS_TX_STALL_MS;
        }
        else {
            websocket->tx_fail_streak++;
            websocket->tx_blocked_ms += blocked_ms;
        }
        total = -1;
        break;
    }

    if(total == len) {
        /* 完整写出一帧说明发送通道可用，清空受阻统计 */
        websocket->tx_fail_streak = 0;
        websocket->tx_blocked_ms = 0;
    }

#ifdef ENABLE_THREADS
    pthread_mutex_unlock(&websocket->write_lock);
#endif

    return total;
}

bool axk_websocket_client_tx_stalled(const axk_websocket_client_t *websocket) {
    if(websocket == NULL) {
        return false;
    }
    return websocket->tx_fail_streak >= AXK_WS_TX_FAIL_STREAK_MAX ||
           websocket->tx_blocked_ms >= AXK_WS_TX_STALL_MS;
}

bool axk_websocket_client_heartbeat_lost(const axk_websocket_client_t *websocket,
                                        uint32_t timeout_ms) {
    if(websocket == NULL || websocket->ping_pending == 0) {
        return false;
    }
    return (axk_task_get_tick_ms() - websocket->last_ping_ms) >= timeout_ms;
}

void axk_websocket_client_onopen(axk_websocket_client_t *websocket) {
    if(websocket->subprotocol != NULL && websocket->subprotocol->onopen != NULL) {
        websocket->subprotocol->onopen(websocket);
    }
}

void axk_websocket_client_onmessage(axk_websocket_client_t *websocket, axk_ws_message_t *message) {
    if(websocket->subprotocol != NULL && websocket->subprotocol->onmessage != NULL) {
        websocket->subprotocol->onmessage(websocket, message);
    }
}

void axk_websocket_client_onclose(axk_websocket_client_t *websocket, int code, const char *message) {
    if(websocket->subprotocol != NULL && websocket->subprotocol->onclose != NULL) {
        websocket->subprotocol->onclose(websocket, code, message);
    }
}

void axk_websocket_client_onerror(axk_websocket_client_t *websocket, const char *error) {
    if(websocket->subprotocol != NULL && websocket->subprotocol->onerror != NULL) {
        websocket->subprotocol->onerror(websocket, error);
    }
}
