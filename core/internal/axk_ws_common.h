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

#ifndef AXK_WS_COMMON_H
#define AXK_WS_COMMON_H

#include <stdlib.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdbool.h>

#include "axk_utf8.h"

/* 资源与策略取值须先于下方 #ifndef 默认值到达：芯片档案经 axk_config.h 引入，
 * 未被芯片覆写时再回落到本文件默认值 */
#include "axk_config.h"

#include "sys/socket.h"

#ifdef HAVE_CONFIG_H
    #include "../../config.h"
#endif

// #define ENABLE_WEBSOCKET_DEBUG

#ifdef ENABLE_WEBSOCKET_DEBUG
#define AXK_WS_DEBUG(...)	printf(__VA_ARGS__)
#else
#define AXK_WS_DEBUG(...)
#endif

#define AXK_WS_ENABLE_TLS

#ifdef AXK_WS_ENABLE_TLS
/* mbedTLS 配置头：v2 为 config.h、v3 改为 build_info.h，按实际存在的头文件选择，
 * 使同一份代码在两种 mbedTLS 版本下均可编译 */
#if defined(__has_include)
#if __has_include("mbedtls/build_info.h")
#include "mbedtls/build_info.h"
#else
#include "mbedtls/config.h"
#endif
#else
#include "mbedtls/config.h"
#endif
#include "mbedtls/ssl.h"
/* v2 为 net.h、v3 改为 net_sockets.h */
#if defined(__has_include)
#if __has_include("mbedtls/net_sockets.h")
#include "mbedtls/net_sockets.h"
#else
#include "mbedtls/net.h"
#endif
#else
#include "mbedtls/net.h"
#endif
#include "mbedtls/entropy.h"
#include "mbedtls/ctr_drbg.h"
#include "mbedtls/error.h"
#if defined(MBEDTLS_SSL_CACHE_C)
#include "mbedtls/ssl_cache.h"
#endif
#endif

#if defined(__linux__)
	#include <endian.h>
#elif defined(__FreeBSD__) || defined(__NetBSD__)
	#include <sys/endian.h>
#elif defined(__OpenBSD__)
	#define be16toh(x) betoh16(x)
	#define be32toh(x) betoh32(x)
	#define be64toh(x) betoh64(x)
#endif

#define AXK_WS_HTONL64(p) {\
	(char)(((p & ((uint64_t)0xff <<  0)) >>  0) & 0xff), (char)(((p & ((uint64_t)0xff <<  8)) >>  8) & 0xff), \
	(char)(((p & ((uint64_t)0xff << 16)) >> 16) & 0xff), (char)(((p & ((uint64_t)0xff << 24)) >> 24) & 0xff), \
	(char)(((p & ((uint64_t)0xff << 32)) >> 32) & 0xff), (char)(((p & ((uint64_t)0xff << 40)) >> 40) & 0xff), \
	(char)(((p & ((uint64_t)0xff << 48)) >> 48) & 0xff), (char)(((p & ((uint64_t)0xff << 56)) >> 56) & 0xff) }

#ifndef AXK_WS_HANDSHAKE_BUFFER_MAX
	#define AXK_WS_HANDSHAKE_BUFFER_MAX 2048  // bytes
#endif

#ifndef AXK_WS_DATA_BUFFER_MAX
	#define AXK_WS_DATA_BUFFER_MAX 4096     // bytes
#endif

#define AXK_WS_VERSION "0.1a"

#define AXK_WS_STATE_CONNECTING   (1 << 0)
#define AXK_WS_STATE_CONNECTED    (1 << 1)
#define AXK_WS_STATE_OPEN         (1 << 2)
#define AXK_WS_STATE_CLOSING      (1 << 3)
#define AXK_WS_STATE_CLOSED       (1 << 4)

#define AXK_WS_FLAG_SSL           (1 << 0)

#define AXK_WS_HANDSHAKE_HAS_UPGRADE    (1 << 0)
#define AXK_WS_HANDSHAKE_HAS_CONNECTION (1 << 1)
#define AXK_WS_HANDSHAKE_HAS_KEY        (1 << 2)
#define AXK_WS_HANDSHAKE_HAS_VERSION    (1 << 3)
#define AXK_WS_HANDSHAKE_HAS_ACCEPT     (1 << 4)

#ifdef __cplusplus
extern "C" {
#endif

typedef int ssize_t;

typedef enum {
	AXK_WS_OP_CONTINUATION = 0x00,
	AXK_WS_OP_TEXT = 0x01,
	AXK_WS_OP_BINARY = 0x02,
	AXK_WS_OP_CLOSE = 0x08,
	AXK_WS_OP_PING = 0x09,
	AXK_WS_OP_PONG = 0x0A,
} axk_ws_opcode_t;

typedef struct {
	bool fin;
	bool rsv1;
	bool rsv2;
	bool rsv3;
	axk_ws_opcode_t opcode;
	bool mask;
	uint64_t payload_len;
	uint32_t masking_key[4];
} axk_ws_frame_t;

typedef struct {
	uint32_t opcode;
	uint64_t payload_len;
	char *payload;
} axk_ws_message_t;

typedef struct {
	char *name;
	void (*onopen)(void *arg);
	void (*onmessage)(void *arg, axk_ws_message_t *message);
	void (*onclose)(void *arg, int code, const char *message);
	void (*onerror)(void *arg, const char *error);
} axk_ws_subprotocol_t;

char* axk_ws_create_key_challenge_response(const char *seckey);
char* axk_ws_base64_encode(const unsigned char *input, int length);
void axk_ws_print_frame(axk_ws_frame_t *frame);

#ifdef __cplusplus
}
#endif

#endif
