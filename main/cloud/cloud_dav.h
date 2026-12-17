/* SPDX-License-Identifier: Apache-2.0
 * 中文：流式WebDAV目录解析；只接受收件目录直属可读文件。
 * English: Streaming WebDAV listing parser for direct readable inbox children.
 */
#pragma once
#include "cloud_protocol.h"
#include <stdio.h>
#define CLOUD_DAV_ENTRY_MAX 750
#define CLOUD_DAV_RECENT_MAX 100
typedef struct {
    char href[241], etag[129], created_at[25], modified[65];
    uint64_t bytes, created_ms, date_ms;
    bool manifest, date_fallback; ///< manifest退休字段恒为false；保留宿主快照兼容 / Retired manifest flag is always false, retained for host snapshots
} cloud_dav_entry_t;
typedef struct {
    size_t count, total_items;
    bool partial;
} cloud_dav_listing_t;
esp_err_t cloud_dav_parse(FILE *xml, const char *decoded_folder_path, cloud_dav_entry_t *out, size_t capacity,
                          bool folders, cloud_dav_listing_t *listing);
