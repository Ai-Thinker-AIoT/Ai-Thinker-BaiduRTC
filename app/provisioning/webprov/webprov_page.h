/**
 * @file      webprov_page.h
 * @brief     网页配网页面资源（gzip 压缩字节）。
 * @author    Master-Yang
 * @date      2026-09-21
 * @version   2.0.0
 */

#ifndef AXK_WEBPROV_PAGE_H
#define AXK_WEBPROV_PAGE_H

#include <stddef.h>

/**
 * @brief  返回 gzip 压缩后的配网页面（只读常量，无需释放）。
 * @param[out]  len  压缩后字节数；不可为 NULL
 * @return  gzip 字节指针；调用方按 len 发送，不按 NUL 截断
 */
const unsigned char *axk_webprov_page_gz(size_t *len);

#endif /* AXK_WEBPROV_PAGE_H */
