/**
 * @file      axk_http_ota.c
 * @brief     BL616CL 联网 OTA：OTA 平台版本查询、固件下载与启动槽切换
 * @author    Master-Yang
 * @date      2026-10-29
 * @version   1.0.0
 *
 * 实现 app/ota/ota.c 声明的 http_ota_task 强符号。链路：
 * - 联网成功后按当前版本向平台查询，服务器返回 169 字节 ai_pack_head
 *   （协议版本、芯片标识、固件 MD5、下载地址）加固件本体；
 * - 固件写入 FW 分区的非活动槽，MD5 校验通过后翻转分区表启动槽并复位；
 * - 下载中断、校验失败或平台无更新时保留当前运行固件，任务自行退出。
 *
 * 同一套 HTTP 会话、下载与校验代码也供恢复出厂使用：查询路径换成
 * factoryOta，由 axk_http_ota_fetch_factory() 阻塞下载，commit 由调用方
 * 在清配置之后单独触发（见 axk_http_ota.h）。
 *
 * 约束：
 * - 只写 FW 分区的非活动槽，不碰 media，也不改写正在运行的槽；
 * - 平台响应必须带 Content-Length 且状态码为 200，分块传输不支持；
 * - 任务栈、缓冲与超时取自 core/api/axk_config.h，本文件不定义资源类常量。
 */

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>

#include "FreeRTOS.h"
#include "task.h"

#include <lwip/sockets.h>

#include "bflb_boot2.h"
#include "bflb_flash.h"
#include "bflb_mtd.h"
#include "bl_sys.h"
#include "mbedtls/md5.h"

#include "axk_hal_wifi.h"
#include "axk_config.h"
#include "axk_event.h"
#include "axk_pal/axk_pal_net.h"
#include "axk_rtc_audio.h"
#include "axk_rtc_cfg.h"
#include "axk_rtc_hw.h"
#include "axk_rtc_main.h"
#include "prov_entry.h"
#include "ota.h"

#define OTA_INFO axk_ota_device_info_get()

#include "axk_http_ota.h"

/* 平台包头：协议版本 5 B + 芯片标识 4 B + MD5 32 B（ASCII）+ 下载地址 128 B */
#define AXK_OTA_HTTP_HEAD_LEN       169
#define AXK_OTA_HTTP_HEAD_MD5_OFF   9
#define AXK_OTA_HTTP_MD5_LEN        16

/* Flash 扇区：擦除与写入按 4 KB 对齐 */
#define AXK_OTA_HTTP_SECTOR_SIZE    4096

/* 平台查询接口；board 与 flash 取值须与平台上的产品登记一致 */
#define AXK_OTA_HTTP_PATH_FMT \
    "/api/api/v1/wechat/device/ota?version=%s&platform=5" \
    "&mac=%02X%02X%02X%02X%02X%02X&board=BL616CL&flash=32" \
    "&produce=%s&productKey=%s"

/* 出厂固件查询接口：按产品 Key 取平台登记的出厂包，MAC/版本只作调用记录 */
#define AXK_OTA_HTTP_FACTORY_PATH_FMT \
    "/api/api/v1/wechat/device/factoryOta?productKey=%s" \
    "&mac=%02X%02X%02X%02X%02X%02X&version=%s"

#define AXK_OTA_HTTP_STATUS_UPDATING "OTA_UPDATING"
#define AXK_OTA_HTTP_STATUS_OK       "OTA_OK"
#define AXK_OTA_HTTP_STATUS_FAIL     "OTA_FAIL"

/* 升级提示音索引：与 7014 串口 OTA 共用 core 配置中的 22/23/24 */
#define AXK_OTA_HTTP_VOICE_UPDATING  AXK_OTA_VOICE_UPDATING
#define AXK_OTA_HTTP_VOICE_OK        AXK_OTA_VOICE_OK
#define AXK_OTA_HTTP_VOICE_FAIL      AXK_OTA_VOICE_FAIL

/* 接收缓冲：HTTP 头与固件共用；状态在 axk_ota_http_read_header 中重置 */
static uint8_t s_axk_ota_rx_buf[AXK_OTA_HTTP_BUF_SIZE];
static int s_axk_ota_rx_len;
static int s_axk_ota_rx_pos;

/* 固件分块缓冲：与 Flash 扇区同大小，每轮擦除、读取、写入一块 */
static uint8_t s_axk_ota_fw_buf[AXK_OTA_HTTP_SECTOR_SIZE];

/* 由 app/ota/ota.c 创建并维护的任务句柄与运行标志 */
extern bool ota_running;
extern TaskHandle_t wifi_module_ota_task_handle;
extern TaskHandle_t vb6824_module_ota_task_handle;

/* 联网状态：与 app/ota/ota.c 的 LED 指示使用同一来源 */
extern uint8_t g_wifi_sta_is_connected;

/* 预编译语音兼容库提供的持久化 OTA 状态：下次启动由 app/ota/ota.c 上报 */
extern void save_ota_status(int status);

/**
 * @brief  发布 OTA 状态文本。
 */
static void axk_ota_http_publish(const char *text)
{
    axk_event_status_t ev;

    ev.text = text;
    ev.raw = false;
    axk_event_publish(AXK_EVENT_STATUS, &ev);
}

/**
 * @brief  设置套接字读写超时。
 */
static int axk_ota_http_set_timeout(int fd, int opt, uint32_t ms)
{
    struct timeval tv;

    tv.tv_sec = (long)(ms / 1000);
    tv.tv_usec = (long)((ms % 1000) * 1000);
    return setsockopt(fd, SOL_SOCKET, opt, &tv, sizeof(tv));
}

/**
 * @brief  发送完整请求；套接字可能短写。
 */
static int axk_ota_http_send_all(int fd, const uint8_t *data, int len)
{
    int sent = 0;

    while (sent < len) {
        int n = axk_net_send(fd, data + sent, (size_t)(len - sent));
        if (n <= 0) {
            return -1;
        }
        sent += n;
    }
    return 0;
}

/**
 * @brief  忽略大小写比较前缀。
 */
static bool axk_ota_http_prefix_ci(const char *text, const char *prefix)
{
    while (*prefix != '\0') {
        char a = *text++;
        char b = *prefix++;

        if (a >= 'A' && a <= 'Z') {
            a = (char)(a - 'A' + 'a');
        }
        if (b >= 'A' && b <= 'Z') {
            b = (char)(b - 'A' + 'a');
        }
        if (a != b || a == '\0') {
            return false;
        }
    }
    return true;
}

/**
 * @brief  把平台包头中的 32 位十六进制 MD5 转成 16 字节。
 * @return 0 成功；-1 含非法字符
 */
static int axk_ota_http_hex_to_bin(const uint8_t *hex, uint8_t *out, int out_len)
{
    int i;

    for (i = 0; i < out_len; i++) {
        int hi;
        int lo;
        char c;

        c = (char)hex[i * 2];
        if (c >= '0' && c <= '9') {
            hi = c - '0';
        } else if (c >= 'A' && c <= 'F') {
            hi = c - 'A' + 10;
        } else if (c >= 'a' && c <= 'f') {
            hi = c - 'a' + 10;
        } else {
            return -1;
        }

        c = (char)hex[i * 2 + 1];
        if (c >= '0' && c <= '9') {
            lo = c - '0';
        } else if (c >= 'A' && c <= 'F') {
            lo = c - 'A' + 10;
        } else if (c >= 'a' && c <= 'f') {
            lo = c - 'a' + 10;
        } else {
            return -1;
        }

        out[i] = (uint8_t)((hi << 4) | lo);
    }
    return 0;
}

/**
 * @brief  读取并解析 HTTP 响应头。
 *
 * @param[in]  fd        已连接的套接字
 * @param[out] body_len  Content-Length（包体总长）
 * @param[out] etag      ETag 头原文（去引号），可为 NULL；用于出厂包 MD5
 * @param[in]  etag_len  etag 缓冲长度
 * @return AXK_HTTP_OTA_OK 成功；负值为错误码
 *
 * 读取到的包体字节保留在接收缓冲中，由 axk_ota_http_stream_read 继续消费。
 * 404/204 与空包体按“无出厂包/无更新”返回，便于调用方区分重试与否。
 */
static int axk_ota_http_read_header(int fd, int *body_len,
                                    char *etag, size_t etag_len)
{
    int len = 0;
    int end = -1;
    int i;
    int status;
    int content_len = -1;
    uint8_t saved;
    const int limit = (int)sizeof(s_axk_ota_rx_buf) - 1;

    if (etag != NULL && etag_len > 0) {
        etag[0] = '\0';
    }

    while (len < limit) {
        int n = axk_net_recv(fd, s_axk_ota_rx_buf + len, (size_t)(limit - len));

        if (n <= 0) {
            return AXK_HTTP_OTA_ERR_NET;
        }
        len += n;

        for (i = 0; i + 3 < len; i++) {
            if (s_axk_ota_rx_buf[i] == '\r' &&
                s_axk_ota_rx_buf[i + 1] == '\n' &&
                s_axk_ota_rx_buf[i + 2] == '\r' &&
                s_axk_ota_rx_buf[i + 3] == '\n') {
                end = i;
                break;
            }
        }
        if (end >= 0) {
            break;
        }
    }
    if (end < 0) {
        printf("[OTA-HTTP] response header too large\r\n");
        return AXK_HTTP_OTA_ERR_BAD_PACKAGE;
    }

    s_axk_ota_rx_len = len;
    s_axk_ota_rx_pos = end + 4;

    if (len < 12 || memcmp(s_axk_ota_rx_buf, "HTTP/", 5) != 0) {
        printf("[OTA-HTTP] invalid response line\r\n");
        return AXK_HTTP_OTA_ERR_BAD_PACKAGE;
    }

    status = atoi((const char *)s_axk_ota_rx_buf + 9);
    if (status == 404 || status == 204) {
        /* 平台的“无更新”约定：404；204 作为兼容分支 */
        printf("[OTA-HTTP] no update (%d)\r\n", status);
        return AXK_HTTP_OTA_ERR_NO_PACKAGE;
    }
    if (status != 200) {
        printf("[OTA-HTTP] http status %d\r\n", status);
        return AXK_HTTP_OTA_ERR_NET;
    }

    saved = s_axk_ota_rx_buf[end + 4];
    s_axk_ota_rx_buf[end + 4] = '\0';
    {
        char *line = strstr((char *)s_axk_ota_rx_buf, "\r\n");

        while (line != NULL && line < (char *)s_axk_ota_rx_buf + end) {
            line += 2;
            if (axk_ota_http_prefix_ci(line, "content-length:")) {
                content_len = atoi(line + 15);
            } else if (etag != NULL && etag_len > 0 &&
                       axk_ota_http_prefix_ci(line, "etag:")) {
                const char *v = line + 5;
                size_t n = 0;

                while (*v == ' ' || *v == '\t') {
                    v++;
                }
                if (v[0] == 'W' && v[1] == '/') {
                    v += 2;
                }
                if (*v == '"') {
                    v++;
                }
                while (v[n] != '\0' && v[n] != '"' &&
                       v[n] != '\r' && v[n] != '\n' &&
                       n + 1 < etag_len) {
                    etag[n] = v[n];
                    n++;
                }
                etag[n] = '\0';
            }
            line = strstr(line, "\r\n");
        }
    }
    s_axk_ota_rx_buf[end + 4] = saved;

    if (content_len < 0) {
        printf("[OTA-HTTP] no content-length\r\n");
        return AXK_HTTP_OTA_ERR_BAD_PACKAGE;
    }

    *body_len = content_len;
    return AXK_HTTP_OTA_OK;
}

/**
 * @brief  从响应流读取指定字节数，先消费缓冲内已有包体。
 * @return 0 成功；-1 连接中断或读取失败
 */
static int axk_ota_http_stream_read(int fd, uint8_t *dst, int want)
{
    int done = 0;

    while (done < want) {
        int avail;
        int take;

        if (s_axk_ota_rx_pos >= s_axk_ota_rx_len) {
            int n = axk_net_recv(fd, s_axk_ota_rx_buf,
                                 sizeof(s_axk_ota_rx_buf));

            if (n <= 0) {
                printf("[OTA-HTTP] recv failed n=%d errno=%d\r\n", n, errno);
                return -1;
            }
            s_axk_ota_rx_len = n;
            s_axk_ota_rx_pos = 0;
        }

        avail = s_axk_ota_rx_len - s_axk_ota_rx_pos;
        take = (want - done < avail) ? (want - done) : avail;
        memcpy(dst + done, s_axk_ota_rx_buf + s_axk_ota_rx_pos, (size_t)take);
        s_axk_ota_rx_pos += take;
        done += take;
    }
    return 0;
}

/**
 * @brief  建立平台连接；刚重连时 DNS/路由可能未就绪，按次数重试。
 *
 * 每次重试都新建套接字并重新解析域名；连接一旦建立即返回，
 * 404/无更新的判断在请求内完成，不再重试。
 *
 * @return 已连接的套接字；全部失败返回 -1
 */
static int axk_ota_http_connect(void)
{
    int attempt;

    for (attempt = 1; attempt <= AXK_OTA_HTTP_CONNECT_RETRY; attempt++) {
        int fd = axk_net_socket_create();

        if (fd < 0) {
            printf("[OTA-HTTP] socket failed (%d/%d, errno=%d)\r\n",
                   attempt, AXK_OTA_HTTP_CONNECT_RETRY, errno);
            if (attempt < AXK_OTA_HTTP_CONNECT_RETRY) {
                vTaskDelay(pdMS_TO_TICKS(AXK_OTA_HTTP_RETRY_DELAY_MS * attempt));
            }
            continue;
        }
        (void)axk_ota_http_set_timeout(fd, SO_RCVTIMEO,
                                       AXK_OTA_HTTP_RECV_TIMEOUT_MS);
        (void)axk_ota_http_set_timeout(fd, SO_SNDTIMEO,
                                       AXK_OTA_HTTP_CONNECT_TIMEOUT_MS);

        if (axk_net_connect(fd, OTA_INFO->host, OTA_INFO->port,
                            AXK_OTA_HTTP_CONNECT_TIMEOUT_MS) == 0) {
            if (attempt > 1) {
                printf("[OTA-HTTP] connect ok on attempt %d\r\n", attempt);
            }
            return fd;
        }

        printf("[OTA-HTTP] connect %s:%d failed (%d/%d)\r\n",
               OTA_INFO->host, OTA_INFO->port,
               attempt, AXK_OTA_HTTP_CONNECT_RETRY);
        axk_net_close(fd);

        if (attempt < AXK_OTA_HTTP_CONNECT_RETRY) {
            vTaskDelay(pdMS_TO_TICKS(AXK_OTA_HTTP_RETRY_DELAY_MS * attempt));
        }
    }
    return -1;
}

/* 一次下载会话：套接字、包体长度、MD5 与备份槽句柄。 */
typedef struct {
    int                 fd;          /* 已连接的套接字；-1 表示未建立 */
    int                 body_len;    /* Content-Length */
    uint32_t            fw_len;      /* 固件本体长度 */
    uint8_t             expect_md5[AXK_OTA_HTTP_MD5_LEN];
    uint8_t             pushback[4]; /* 已读出的包体首部，供格式判定后回放 */
    int                 pushback_len;
    bflb_mtd_handle_t   mtd;         /* FW 备份槽句柄；NULL 表示未打开 */
    bflb_mtd_info_t     mtd_info;    /* 备份槽偏移与容量 */
} axk_ota_http_session_t;

/* 正常联网 OTA 的启动上下文：记录是否为本次升级停过业务。 */
typedef struct {
    bool update_started;
} axk_ota_http_update_t;

/**
 * @brief  复位会话状态。
 */
static void axk_ota_http_session_reset(axk_ota_http_session_t *s)
{
    memset(s, 0, sizeof(*s));
    s->fd = -1;
    s->mtd = NULL;
}

/**
 * @brief  关闭会话持有的套接字与分区句柄。
 */
static void axk_ota_http_session_close(axk_ota_http_session_t *s)
{
    if (s->fd >= 0) {
        axk_net_close(s->fd);
        s->fd = -1;
    }
    if (s->mtd != NULL) {
        bflb_mtd_close(s->mtd);
        s->mtd = NULL;
    }
}

/**
 * @brief  会话读取：先回放格式判定时已读出的包体首部，再读套接字。
 * @return 0 成功；-1 连接中断或读取失败
 */
static int axk_ota_http_session_read(axk_ota_http_session_t *s,
                                     uint8_t *dst, int want)
{
    int done = 0;

    if (s->pushback_len > 0) {
        int n = (want < s->pushback_len) ? want : s->pushback_len;

        memcpy(dst, s->pushback, (size_t)n);
        memmove(s->pushback, s->pushback + n,
                (size_t)(s->pushback_len - n));
        s->pushback_len -= n;
        done = n;
    }
    if (done < want) {
        return axk_ota_http_stream_read(s->fd, dst + done, want - done);
    }
    return 0;
}

/**
 * @brief  建立连接、请求平台并解析响应，打开 FW 备份槽。
 *
 * @param[in,out] s    会话（由 reset 初始化）
 * @param[in]     path 请求路径
 * @return AXK_HTTP_OTA_OK 成功；负值错误码
 *
 * 包体格式按首 4 字节自动判定：BFNP 为完整 .bin.ota（MD5 取响应头 ETag），
 * 否则按 169 字节包头 + 镜像解析。工具处理过的包与原始包都能下载。
 */
static int axk_ota_http_session_open(axk_ota_http_session_t *s,
                                     const char *path)
{
    uint8_t head[AXK_OTA_HTTP_HEAD_LEN];
    char etag[40];
    char req[320];
    int req_len;
    int rc;

    s->fd = axk_ota_http_connect();
    if (s->fd < 0) {
        printf("[OTA-HTTP] connect failed after retries\r\n");
        return AXK_HTTP_OTA_ERR_NET;
    }

    req_len = snprintf(req, sizeof(req),
                       "GET %s HTTP/1.1\r\nHost: %s\r\n"
                       "Connection: close\r\n\r\n",
                       path, OTA_INFO->host);
    if (req_len <= 0 || req_len >= (int)sizeof(req)) {
        printf("[OTA-HTTP] request too long\r\n");
        return AXK_HTTP_OTA_ERR_BAD_PACKAGE;
    }
    if (axk_ota_http_send_all(s->fd, (const uint8_t *)req, req_len) != 0) {
        printf("[OTA-HTTP] send request failed\r\n");
        return AXK_HTTP_OTA_ERR_NET;
    }

    rc = axk_ota_http_read_header(s->fd, &s->body_len, etag, sizeof(etag));
    if (rc != AXK_HTTP_OTA_OK) {
        return rc;
    }
    if (s->body_len == 0) {
        printf("[OTA-HTTP] no update\r\n");
        return AXK_HTTP_OTA_ERR_NO_PACKAGE;
    }

    {
        uint8_t magic[4];
        int peek = (s->body_len < (int)sizeof(magic)) ?
                   s->body_len : (int)sizeof(magic);
        bool raw;

        if (axk_ota_http_stream_read(s->fd, magic, peek) != 0) {
            printf("[OTA-HTTP] read body magic failed\r\n");
            return AXK_HTTP_OTA_ERR_NET;
        }
        memcpy(s->pushback, magic, (size_t)peek);
        s->pushback_len = peek;
        raw = (peek == 4 && memcmp(magic, "BFNP", 4) == 0);

        if (raw) {
            s->fw_len = (uint32_t)s->body_len;
            if (etag[0] == '\0' ||
                axk_ota_http_hex_to_bin((const uint8_t *)etag,
                                        s->expect_md5,
                                        (int)sizeof(s->expect_md5)) != 0) {
                printf("[OTA-HTTP] raw image md5 missing in ETag\r\n");
                return AXK_HTTP_OTA_ERR_BAD_PACKAGE;
            }
            printf("[OTA-HTTP] raw image %u bytes md5=%.32s\r\n",
                   s->fw_len, etag);
        } else {
            if (s->body_len < AXK_OTA_HTTP_HEAD_LEN) {
                printf("[OTA-HTTP] body too short: %d\r\n", s->body_len);
                return AXK_HTTP_OTA_ERR_BAD_PACKAGE;
            }

            s->fw_len = (uint32_t)(s->body_len - AXK_OTA_HTTP_HEAD_LEN);
            if (axk_ota_http_session_read(s, head, (int)sizeof(head)) != 0) {
                printf("[OTA-HTTP] read pack head failed\r\n");
                return AXK_HTTP_OTA_ERR_NET;
            }

            /* 平台无新版本时可能返回 JSON 说明；按无包处理，避免误判为坏包 */
            if (head[0] == '{') {
                printf("[OTA-HTTP] no update (json): %.32s\r\n",
                       (const char *)head);
                return AXK_HTTP_OTA_ERR_NO_PACKAGE;
            }

            printf("[OTA-HTTP] pack head ver=%.5s chip=%.4s fw=%u\r\n",
                   (const char *)head, (const char *)head + 5, s->fw_len);

            if (axk_ota_http_hex_to_bin(head + AXK_OTA_HTTP_HEAD_MD5_OFF,
                                        s->expect_md5,
                                        (int)sizeof(s->expect_md5)) != 0) {
                printf("[OTA-HTTP] invalid md5 field\r\n");
                return AXK_HTTP_OTA_ERR_BAD_PACKAGE;
            }
        }
    }

    if (bflb_mtd_open(BFLB_MTD_PARTITION_NAME_FW_DEFAULT, &s->mtd,
                      BFLB_MTD_OPEN_FLAG_BACKUP) != 0) {
        printf("[OTA-HTTP] open FW backup failed\r\n");
        s->mtd = NULL;
        return AXK_HTTP_OTA_ERR_FLASH;
    }
    if (bflb_mtd_info(s->mtd, &s->mtd_info) != 0) {
        printf("[OTA-HTTP] read FW info failed\r\n");
        return AXK_HTTP_OTA_ERR_FLASH;
    }
    printf("[OTA-HTTP] target slot 0x%08x size 0x%x\r\n",
           s->mtd_info.offset, s->mtd_info.size);

    if (s->fw_len > s->mtd_info.size) {
        printf("[OTA-HTTP] image too large: %u > %u\r\n",
               s->fw_len, s->mtd_info.size);
        return AXK_HTTP_OTA_ERR_NO_SPACE;
    }
    return AXK_HTTP_OTA_OK;
}

/**
 * @brief  下载包体到备份槽并做 MD5 与回读校验。
 *
 * 每次调用都从偏移 0 重新擦写，失败重试不会保留半包。
 *
 * @return AXK_HTTP_OTA_OK 成功；负值错误码
 */
static int axk_ota_http_session_download(axk_ota_http_session_t *s)
{
    mbedtls_md5_context md5_ctx;
    uint8_t digest[AXK_OTA_HTTP_MD5_LEN];
    uint32_t written = 0;
    uint32_t next_log = 64 * 1024;
    uint32_t off;
    int rc = AXK_HTTP_OTA_ERR_FLASH;

    mbedtls_md5_init(&md5_ctx);
    mbedtls_md5_starts(&md5_ctx);
    printf("[OTA-HTTP] download start\r\n");

    while (written < s->fw_len) {
        int chunk = (int)(s->fw_len - written);

        if (chunk > AXK_OTA_HTTP_SECTOR_SIZE) {
            chunk = AXK_OTA_HTTP_SECTOR_SIZE;
        }
        /* 擦一块、读一块、写一块。擦除与下载交错，HTTP 连接始终有数据流动，
         * WiFi 后台任务在每次网络读取时获得调度；避免整片擦除期间连续错过
         * AP 信标帧。 */
        if (bflb_flash_erase(s->mtd_info.offset + written,
                             AXK_OTA_HTTP_SECTOR_SIZE) != 0) {
            printf("[OTA-HTTP] erase failed at %u\r\n", written);
            goto out;
        }
        if (axk_ota_http_session_read(s, s_axk_ota_fw_buf, chunk) != 0) {
            printf("[OTA-HTTP] read failed at %u/%u errno=%d\r\n",
                   written, s->fw_len, errno);
            rc = AXK_HTTP_OTA_ERR_NET;
            goto out;
        }
        mbedtls_md5_update(&md5_ctx, s_axk_ota_fw_buf, (size_t)chunk);
        if (bflb_flash_write(s->mtd_info.offset + written, s_axk_ota_fw_buf,
                             (uint32_t)chunk) != 0) {
            printf("[OTA-HTTP] write failed at %u\r\n", written);
            goto out;
        }
        written += (uint32_t)chunk;
        vTaskDelay(pdMS_TO_TICKS(5));
        if (written >= next_log) {
            printf("[OTA-HTTP] %u/%u\r\n", written, s->fw_len);
            next_log += 64 * 1024;
        }
    }
    mbedtls_md5_finish(&md5_ctx, digest);

    if (memcmp(digest, s->expect_md5, sizeof(digest)) != 0) {
        printf("[OTA-HTTP] md5 mismatch\r\n");
        rc = AXK_HTTP_OTA_ERR_VERIFY;
        goto out;
    }

    /* 回读校验：MTD 的写封装不返回底层错误，必须从 flash 读回确认落盘内容 */
    printf("[OTA-HTTP] verify flash\r\n");
    mbedtls_md5_starts(&md5_ctx);
    for (off = 0; off < s->fw_len;) {
        int chunk = (int)(s->fw_len - off);

        if (chunk > (int)sizeof(s_axk_ota_fw_buf)) {
            chunk = (int)sizeof(s_axk_ota_fw_buf);
        }
        if (bflb_flash_read(s->mtd_info.offset + off, s_axk_ota_fw_buf,
                            (uint32_t)chunk) != 0) {
            printf("[OTA-HTTP] readback failed at %u\r\n", off);
            goto out;
        }
        mbedtls_md5_update(&md5_ctx, s_axk_ota_fw_buf, (size_t)chunk);
        off += (uint32_t)chunk;
    }
    mbedtls_md5_finish(&md5_ctx, digest);
    if (memcmp(digest, s->expect_md5, sizeof(digest)) != 0) {
        printf("[OTA-HTTP] readback mismatch\r\n");
        rc = AXK_HTTP_OTA_ERR_VERIFY;
        goto out;
    }

    rc = AXK_HTTP_OTA_OK;

out:
    mbedtls_md5_free(&md5_ctx);
    return rc;
}

/**
 * @brief  查询并下载整包，网络/校验失败时整包重试。
 *
 * @param[in]  path      请求路径
 * @param[in]  on_valid  包有效、开始写 flash 前调用（可为 NULL）
 * @param[in]  ctx       on_valid 的上下文
 * @param[out] fw_len    固件本体长度
 * @return AXK_HTTP_OTA_OK 成功；负值错误码
 */
static int axk_ota_http_fetch(const char *path,
                              void (*on_valid)(void *ctx), void *ctx,
                              uint32_t *fw_len)
{
    axk_ota_http_session_t s;
    bool started = false;
    int attempt = 1;
    int rc;

    for (;;) {
        axk_ota_http_session_reset(&s);

        printf("[OTA-HTTP] query %s (attempt %d/%d)\r\n",
               path, attempt, AXK_OTA_HTTP_ATTEMPT_MAX);
        rc = axk_ota_http_session_open(&s, path);
        if (rc != AXK_HTTP_OTA_OK) {
            axk_ota_http_session_close(&s);
            return rc;
        }

        if (!started) {
            started = true;
            if (on_valid != NULL) {
                on_valid(ctx);
            }
        }

        rc = axk_ota_http_session_download(&s);
        axk_ota_http_session_close(&s);
        if (rc == AXK_HTTP_OTA_OK) {
            *fw_len = s.fw_len;
            return AXK_HTTP_OTA_OK;
        }
        if (rc != AXK_HTTP_OTA_ERR_NET && rc != AXK_HTTP_OTA_ERR_VERIFY) {
            return rc;
        }
        if (attempt >= AXK_OTA_HTTP_ATTEMPT_MAX) {
            printf("[OTA-HTTP] retries exhausted\r\n");
            return rc;
        }
        attempt++;
        printf("[OTA-HTTP] retry download (%d/%d)\r\n",
               attempt, AXK_OTA_HTTP_ATTEMPT_MAX);
        vTaskDelay(pdMS_TO_TICKS(AXK_OTA_HTTP_RETRY_DELAY_MS * attempt));
    }
}

/**
 * @brief  把已校验的 FW 备份槽切换为启动槽。
 */
int axk_http_ota_commit(uint32_t fw_len)
{
    bflb_partition_config_t entry;

    if (bflb_boot2_get_active_entries(BOOT2_PARTITION_TYPE_FW, &entry) != 0) {
        printf("[OTA-HTTP] read FW entry failed\r\n");
        return AXK_HTTP_OTA_ERR_FLASH;
    }
    entry.len = fw_len;
    /* mfg 与 FW 备份槽地址重叠：先清掉 mfg 条目，再翻转 FW 启动槽 */
    bflb_update_mfg_ptable();
    if (bflb_boot2_update_ptable(&entry) != 0) {
        printf("[OTA-HTTP] update ptable failed\r\n");
        return AXK_HTTP_OTA_ERR_FLASH;
    }
    return AXK_HTTP_OTA_OK;
}

/**
 * @brief  查询并下载平台登记的出厂固件到备份槽（阻塞，含整包重试）。
 */
int axk_http_ota_fetch_factory(uint32_t *fw_len)
{
    uint8_t mac[6] = {0};
    char path[256];
    const char *product_key;
    int len;
    int rc;

    if (fw_len == NULL) {
        return AXK_HTTP_OTA_ERR_BAD_PACKAGE;
    }
    if (axk_hal_wifi_get_mac(mac) != 0) {
        printf("[OTA-HTTP] factory mac read failed\r\n");
        return AXK_HTTP_OTA_ERR_NET;
    }

    product_key = g_axk_ota_device_info.product_key;
    if (product_key == NULL) {
        product_key = OTA_INFO->product_key;
    }

    len = snprintf(path, sizeof(path), AXK_OTA_HTTP_FACTORY_PATH_FMT,
                   product_key,
                   mac[0], mac[1], mac[2], mac[3], mac[4], mac[5],
                   version_info.fw_version);
    if (len <= 0 || len >= (int)sizeof(path)) {
        printf("[OTA-HTTP] factory path too long\r\n");
        return AXK_HTTP_OTA_ERR_BAD_PACKAGE;
    }

    rc = axk_ota_http_fetch(path, NULL, NULL, fw_len);
    if (rc == AXK_HTTP_OTA_OK) {
        printf("[OTA-HTTP] factory download ok, %u bytes\r\n", *fw_len);
    } else {
        printf("[OTA-HTTP] factory download failed rc=%d\r\n", rc);
    }
    return rc;
}

/**
 * @brief  正常联网 OTA 进入下载前的业务让位与提示。
 */
static void axk_ota_http_begin_update(void *ctx)
{
    axk_ota_http_update_t *update = ctx;

    update->update_started = true;
    /* OTA 优先：本任务同步进入独占，先停会话/云端/配网与普通提示音，
     * 再播 22。不要依赖指示灯任务异步进入，否则 22 会和停提示音抢状态。 */
    axk_ota_enter_exclusive(AXK_OTA_STATE_ACTIVE);
    ota_running = true;
    axk_ota_http_publish(AXK_OTA_HTTP_STATUS_UPDATING);
    axk_audio_set_sys_voic_index(AXK_OTA_HTTP_VOICE_UPDATING);
    vTaskDelay(pdMS_TO_TICKS(2000));
}

/**
 * @brief  联网 OTA 任务：查询、下载、校验、切换启动槽。
 */
void http_ota_task(void *param)
{
    int ret = -1;
    int i;
    int mac_ret;
    int rc;
    uint32_t fw_len = 0;
    uint8_t mac[6] = {0};
    char path[256];
    axk_ota_http_update_t update = { false };
    bool peer_was_busy;
    TickType_t peer_wait_start;
    const char *produce;
    const char *product_key;

    (void)param;

    /* 任务在联网成功时创建，标志可能晚于任务启动 */
    for (i = 0; i < 50 && g_wifi_sta_is_connected == 0; i++) {
        vTaskDelay(pdMS_TO_TICKS(100));
    }
    if (g_wifi_sta_is_connected == 0) {
        printf("[OTA-HTTP] wifi not connected, skip\r\n");
        goto exit;
    }

    /* 刚拿到 IP 时域名解析与默认路由可能尚未就绪，直接建连会失败；
     * 留出短暂稳定窗口，失败后仍由 axk_ota_http_connect() 重试。 */
    vTaskDelay(pdMS_TO_TICKS(AXK_OTA_HTTP_SETTLE_MS));

    /* GOT_IP 会在配网提交后、门户收尾前触发；此时网页 AP、DNS/HTTP 探测
     * 正在占用 lwIP 套接字与内存，直接查平台容易出现 socket 创建失败。
     * 等配网真正收尾再开始 OTA；超时则本次放弃，等下一次 GOT_IP。 */
    {
        TickType_t prov_wait_start = xTaskGetTickCount();

        while (axk_prov_is_active() &&
               (xTaskGetTickCount() - prov_wait_start) <
                   pdMS_TO_TICKS(AXK_OTA_HTTP_PROV_WAIT_MS)) {
            vTaskDelay(pdMS_TO_TICKS(200));
        }
        if (axk_prov_is_active()) {
            printf("[OTA-HTTP] provisioning still active, skip\r\n");
            goto exit;
        }
    }

    /* 语音模块串口升级优先：其成功路径会在 3 s 后复位主机 */
    peer_was_busy = (vb6824_module_ota_task_handle != NULL) || ota_running;
    peer_wait_start = xTaskGetTickCount();
    while ((vb6824_module_ota_task_handle != NULL || ota_running) &&
           (xTaskGetTickCount() - peer_wait_start) <
               pdMS_TO_TICKS(AXK_OTA_HTTP_PEER_WAIT_MS)) {
        vTaskDelay(pdMS_TO_TICKS(200));
    }
    if (vb6824_module_ota_task_handle != NULL || ota_running) {
        printf("[OTA-HTTP] peer ota busy, skip\r\n");
        goto exit;
    }
    if (peer_was_busy) {
        vTaskDelay(pdMS_TO_TICKS(4000));
    }

    mac_ret = axk_hal_wifi_get_mac(mac);
    if (mac_ret != 0) {
        printf("[OTA-HTTP] mac read failed: %d\r\n", mac_ret);
        goto exit;
    }

    produce = g_axk_ota_device_info.produce;
    product_key = g_axk_ota_device_info.product_key;
    if (produce == NULL) {
        produce = OTA_INFO->produce;
    }
    if (product_key == NULL) {
        product_key = OTA_INFO->product_key;
    }

    snprintf(path, sizeof(path), AXK_OTA_HTTP_PATH_FMT,
             version_info.fw_version,
             mac[0], mac[1], mac[2], mac[3], mac[4], mac[5],
             produce, product_key);

    rc = axk_ota_http_fetch(path, axk_ota_http_begin_update,
                            &update, &fw_len);
    if (rc != AXK_HTTP_OTA_OK) {
        goto exit;
    }

    printf("[OTA-HTTP] md5 ok, commit\r\n");
    rc = axk_http_ota_commit(fw_len);
    if (rc != AXK_HTTP_OTA_OK) {
        goto exit;
    }

    printf("[OTA-HTTP] success, reboot in 3s\r\n");
    save_ota_status(1);
    axk_ota_http_publish(AXK_OTA_HTTP_STATUS_OK);
    axk_audio_set_sys_voic_index(AXK_OTA_HTTP_VOICE_OK);
    ota_running = false;
    vTaskDelay(pdMS_TO_TICKS(3000));
    bl_sys_reset_por();
    ret = 0;
    goto exit;

exit:
    if (update.update_started && ret != 0) {
        printf("[OTA-HTTP] failed, keep current firmware\r\n");
        axk_ota_http_publish(AXK_OTA_HTTP_STATUS_FAIL);
        axk_audio_set_sys_voic_index(AXK_OTA_HTTP_VOICE_FAIL);
    }
    ota_running = false;
    wifi_module_ota_task_handle = NULL;
    vTaskDelete(NULL);
}
