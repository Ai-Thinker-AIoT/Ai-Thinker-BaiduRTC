/**
 * @file      lwipopts_user.h
 * @brief     BL616CL 参考配置：lwIP 选项（Wi-Fi 6 / FHOST 路径）
 * @author    Master-Yang
 * @date      2026-09-12
 * @version   1.0.0
 *
 * lwIP 的 opt.h 优先包含本文件，用于不改动 SDK 源码地覆盖 lwIP 选项。
 *
 * 取值依据 SDK 的 FHOST 参考配置（examples/solution/solution_bl616/
 * image_transmission/config_file/lwipopts_user_fhost.h）。SDK 自带的 Wi-Fi 6
 * 适配配置（components/wireless/wifi6/wifi6_lwip_adapter/include/lwipopts.h）
 * 引用 MACSW_TXDESC_CNTn 与 FHOST_RX_BUF_CNT 两个未定义标识符，直接使用无法编译；
 * 由工程提供 lwipopts_user.h 是本 SDK 版本受支持的配置方式。
 *
 * 与参考配置的差异：
 * - 队列深度按 MACSW default profile 取值（CFG_TXDESC1 = 32、AMPDU 重排缓冲 12）；
 * - 随机数使用平台 bl_rand（硬件 TRNG），不依赖 libc 的 random()；
 * - 不启用 netconn 全双工（业务经 socket API 访问网络，无需该扩展）。
 */

/*
 * Copyright (c) 2001-2003 Swedish Institute of Computer Science.
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without modification,
 * are permitted provided that the following conditions are met:
 *
 * 1. Redistributions of source code must retain the above copyright notice,
 *    this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright notice,
 *    this list of conditions and the following disclaimer in the documentation
 *    and/or other materials provided with the distribution.
 * 3. The name of the author may not be used to endorse or promote products
 *    derived from this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE AUTHOR ``AS IS'' AND ANY EXPRESS OR IMPLIED
 * WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF
 * MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT
 * SHALL THE AUTHOR BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT
 * OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING
 * IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY
 * OF SUCH DAMAGE.
 *
 * This file is part of the lwIP TCP/IP stack.
 *
 * Author: Simon Goldschmidt
 */
#ifndef AXK_LWIPOPTS_USER_H
#define AXK_LWIPOPTS_USER_H

#define LWIP_NETIF_API     1
#define LWIP_DEBUG         1
#define LWIP_STATS_DISPLAY 1
#define SOCKETS_DEBUG      LWIP_DBG_OFF
#ifdef BL616_DHCP_DEBUG
#define DHCP_DEBUG LWIP_DBG_ON
#else
#define DHCP_DEBUG LWIP_DBG_OFF
#endif
#define ICMP_DEBUG                    LWIP_DBG_OFF
#define ETHARP_DEBUG                  LWIP_DBG_OFF
#define LWIP_MULTICAST_PING           1
#define LWIP_BROADCAST_PING           1

#define TCPIP_MBOX_SIZE               64
#define TCPIP_THREAD_STACKSIZE        1024
#define TCPIP_THREAD_PRIO             28

#define DEFAULT_THREAD_STACKSIZE      1024
#define DEFAULT_THREAD_PRIO           1
#define DEFAULT_RAW_RECVMBOX_SIZE     32
#define DEFAULT_UDP_RECVMBOX_SIZE     64
#define DEFAULT_TCP_RECVMBOX_SIZE     64
#define DEFAULT_ACCEPTMBOX_SIZE       32

#define LWIP_NETIF_LOOPBACK           1
#define LWIP_HAVE_LOOPIF              1
#define LWIP_LOOPBACK_MAX_PBUFS       0

#define LWIP_CHKSUM_ALGORITHM         3
#define LWIP_TCPIP_CORE_LOCKING_INPUT 1

/* FHOST 发送路径在 pbuf 前预留 MAC 头与聚合描述空间 */
#define PBUF_LINK_ENCAPSULATION_HLEN  388

#define MEMP_NUM_NETBUF               32
#define MEMP_NUM_NETCONN              16
#define MEMP_NUM_UDP_PCB              16

/* 发送/接收队列深度：与 MACSW default profile 的描述符数量一致 */
#define MAC_TXQ_DEPTH                 32
#define MAC_RXQ_DEPTH                 12

#define IP_REASS_MAX_PBUFS            (2 * MAC_RXQ_DEPTH - 2)
#define MEMP_NUM_REASSDATA            LWIP_MIN((IP_REASS_MAX_PBUFS), 5)

#define TCP_MSS                       (1500 - 40)
#define TCP_WND                       (2 * MAC_RXQ_DEPTH * TCP_MSS)
#define TCP_SND_BUF                   (4 * TCP_MSS)

#define TCP_QUEUE_OOSEQ               1
#define MEMP_NUM_TCP_SEG              ((4 * TCP_SND_BUF) / TCP_MSS)
#define MEMP_NUM_PBUF                 (TCP_SND_BUF / TCP_MSS)
#define PBUF_POOL_SIZE                0
#define LWIP_WND_SCALE                1
#define TCP_RCV_SCALE                 2
#define TCP_SNDLOWAT                  LWIP_MIN(LWIP_MAX(((TCP_SND_BUF) / 4), (2 * TCP_MSS) + 1), (TCP_SND_BUF)-1)

#define MEM_MIN_TCP                   (2300 + MEMP_NUM_PBUF * (100 + PBUF_LINK_ENCAPSULATION_HLEN))
#define MEM_MIN                       MEM_MIN_TCP
#define MEM_ALIGNMENT                 4

#define LWIP_HEAP_SIZE                (16 * 1024)
#define MEM_SIZE                      LWIP_HEAP_SIZE

/* 未知以太网协议的处理钩子由厂商 lwIP 适配层提供，该适配层只在 fhost 路径编译；
 * wl80211 路径下由驱动内部处理，故此处仅在 fhost 路径启用 */
#if defined(CONFIG_FHOST)
#define LWIP_HOOK_FILENAME            "lwiphooks.h"
#endif

#define LWIP_RAW                      1
#define LWIP_MULTICAST_TX_OPTIONS     1

#define LWIP_TIMEVAL_PRIVATE          0 /* 使用 sys/time.h 的 struct timeval */

#define LWIP_ERRNO_STDINCLUDE         1
#define LWIP_SOCKET_SET_ERRNO         1

#define LWIP_DHCP                     1
#define LWIP_DNS                      1
#define LWIP_DNS_SERVER               0
#define LWIP_IGMP                     0
#define LWIP_SO_RCVTIMEO              1
#define LWIP_SO_SNDTIMEO              1
#define SO_REUSE                      1
#define LWIP_TCP_KEEPALIVE            1

extern int *__errno(void);
#define errno (*__errno())

#define LWIP_NETIF_STATUS_CALLBACK    1
#define ETHARP_SUPPORT_STATIC_ENTRIES 1

#define LWIP_SUPPORT_CUSTOM_PBUF      1
#ifdef HIGH_PERFORMANCE_PBUF
#define LWIP_NETIF_TX_SINGLE_PBUF     0
#else
#define LWIP_NETIF_TX_SINGLE_PBUF     1
#endif

extern int bl_rand(void);
#define LWIP_RAND()                   ((u32_t)bl_rand())

#endif /* AXK_LWIPOPTS_USER_H */
