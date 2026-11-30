/* SPDX-License-Identifier: Apache-2.0
 * 中文：阅读器、文件操作和备份共用的书签格式。/ English: Bookmark formats shared by the reader, file operations and backup.
 */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "book_store.h"

#define BOOKMARK_MAX 96
#define BOOKMARK_V2_MAX 24
#define BOOKMARK_V1 UINT32_C(0x52504d31)
#define BOOKMARK_V2 UINT32_C(0x52504d32)
#define BOOKMARK_V3 UINT32_C(0x52504d33)

typedef struct {
    uint32_t magic, file_size, byte_off;
    uint16_t chapter;
    char path[BOOK_STORE_PATH_MAX];
} legacy_reader_bookmark_t;

typedef struct {
    uint16_t chapter, reserved;
    uint32_t byte_off, saved_s;
} reader_bookmark_entry_t;

typedef struct {
    uint32_t magic, file_size;
    uint16_t count, reserved;
    char path[BOOK_STORE_PATH_MAX];
    reader_bookmark_entry_t entries[BOOKMARK_MAX];
} reader_bookmarks_t;

_Static_assert(sizeof(legacy_reader_bookmark_t) == 304 &&
               offsetof(legacy_reader_bookmark_t, path) == 14, "legacy bookmark layout");
_Static_assert(offsetof(reader_bookmarks_t, path) == 12 &&
               offsetof(reader_bookmarks_t, entries) == 300 &&
               sizeof(reader_bookmark_entry_t) == 12 && sizeof(reader_bookmarks_t) == 1452,
               "bookmark layout");

static inline void bookmark_key_for(const char *path, bool current, char key[11]) {
    uint32_t hash = UINT32_C(2166136261);
    for (const unsigned char *p = (const unsigned char *)path; *p; ++p)
        hash = (hash ^ *p) * UINT32_C(16777619);
    snprintf(key, 11, "%c_%08lx", current ? 'v' : 'm', (unsigned long)hash);
}

static inline void bookmark_key(const char *path, char key[11]) {
    bookmark_key_for(path, false, key);
}

static inline size_t bookmark_v3_size(uint16_t count) {
    return offsetof(reader_bookmarks_t, entries) + (size_t)count * sizeof(reader_bookmark_entry_t);
}

// 先核对长度和路径终止符，再让调用方检查归属。/ Validate shape and termination before callers check ownership.
static inline const char *bookmark_record_path(const void *data, size_t size, bool current) {
    if (!data || size < sizeof(uint32_t)) return NULL;
    uint32_t magic;
    memcpy(&magic, data, sizeof(magic));
    if (current && magic != BOOKMARK_V3) return NULL;
    const char *path;
    if (magic == BOOKMARK_V1 && size == sizeof(legacy_reader_bookmark_t)) {
        path = (const char *)data + offsetof(legacy_reader_bookmark_t, path);
    } else if ((magic == BOOKMARK_V2 || magic == BOOKMARK_V3) && size >= bookmark_v3_size(0)) {
        uint16_t count;
        memcpy(&count, (const char *)data + offsetof(reader_bookmarks_t, count), sizeof(count));
        if (magic == BOOKMARK_V2 ? count > BOOKMARK_V2_MAX || size != bookmark_v3_size(BOOKMARK_V2_MAX)
                                 : count > BOOKMARK_MAX || size != bookmark_v3_size(count)) return NULL;
        path = (const char *)data + offsetof(reader_bookmarks_t, path);
    } else {
        return NULL;
    }
    return path[0] == '/' && memchr(path, '\0', BOOK_STORE_PATH_MAX) ? path : NULL;
}
