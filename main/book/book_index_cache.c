/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 * 中文：按路径、大小、修改时间与媒体会话失效的图书索引缓存。
 * English: Book index cache invalidated by path, size, mtime and media session.
 */
#include "book_index_cache.h"
#include "shelf_perf.h"

#include <errno.h>
#include <string.h>
#include <sys/stat.h>
#include <stdatomic.h>
#ifdef ESP_PLATFORM
#include "esp_random.h"
#else
#include <time.h>
#include <unistd.h>
#endif

#define CACHE_MAGIC UINT32_C(0x52494332)
static _Atomic uint32_t s_epoch;
// 以文件元数据分桶，覆盖 FAT 的别名与大小写；碰撞只会多失效。
// Bucket by file metadata to cover FAT aliases and case variants. Collisions only cause extra misses.
static _Atomic uint32_t s_file_epochs[256];

static unsigned file_epoch_bucket(uint64_t size, int64_t modified) {
    uint32_t hash = (uint32_t)size ^ (uint32_t)(size >> 32) ^ (uint32_t)modified;
    hash ^= hash >> 16;
    hash *= UINT32_C(0x7feb352d);
    hash ^= hash >> 15;
    return hash & 255;
}
uint32_t book_index_cache_epoch(void){
    uint32_t value=atomic_load(&s_epoch);
    if(!value){
#ifdef ESP_PLATFORM
        uint32_t seed=esp_random();
#else
        struct timespec now={0};clock_gettime(CLOCK_REALTIME,&now);
        uint32_t seed=(uint32_t)now.tv_nsec^(uint32_t)now.tv_sec^(uint32_t)getpid();
#endif
        if(!seed)seed=1;
        uint32_t empty=0;atomic_compare_exchange_strong(&s_epoch,&empty,seed);
        value=atomic_load(&s_epoch);
    }
    return value;
}
void book_index_cache_invalidate_all(void){
    (void)book_index_cache_epoch();atomic_fetch_add(&s_epoch,1);
}

uint32_t book_index_cache_file_epoch(uint64_t size, int64_t modified) {
    return book_index_cache_epoch() + atomic_load(&s_file_epochs[file_epoch_bucket(size, modified)]);
}

void book_index_cache_invalidate_file(uint64_t size, int64_t modified) {
    atomic_fetch_add(&s_file_epochs[file_epoch_bucket(size, modified)], 1);
}

static uint64_t cache_hash(const char* source, const char* tag) {
    uint64_t hash = UINT64_C(14695981039346656037);
    for (const unsigned char* p = (const unsigned char*)source; *p; ++p)
        hash = (hash ^ *p) * UINT64_C(1099511628211);
    for (const unsigned char* p = (const unsigned char*)tag; *p; ++p)
        hash = (hash ^ *p) * UINT64_C(1099511628211);
    return hash;
}

static bool cache_path(uint64_t hash, const char *tag, char *path, size_t cap) {
    int n = snprintf(path, cap, "/sdcard/.readpico/index/%016llx-%s.bin",
                     (unsigned long long)hash, tag);
    return n > 0 && (size_t)n < cap;
}

void book_index_cache_remove(const char *source, const char *tag) {
    if (!source || strncmp(source, "/sdcard/", 8)) return;
    char path[112];
    if (cache_path(cache_hash(source, tag), tag, path, sizeof(path))) (void)remove(path);
}

bool book_index_cache_prepare(const char* source, const char* tag, uint32_t version,
                              char* path, size_t cap, book_index_cache_header_t* header) {
    if (!source || strncmp(source, "/sdcard/", 8) || !tag || !*tag || !path || !cap || !header)
        return false;
    struct stat st;
    if (stat(source, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size < 0 ||
        (uint64_t)st.st_size > UINT32_MAX) return false;
    uint64_t hash = cache_hash(source, tag);
    *header = (book_index_cache_header_t){
        .magic = CACHE_MAGIC, .version = version, .source_size = (uint32_t)st.st_size,
        .modified = (int64_t)st.st_mtime, .path_hash = hash,
        .media_epoch = book_index_cache_file_epoch(st.st_size, st.st_mtime),
    };
    return cache_path(hash, tag, path, cap);
}

static FILE* cache_open_read(const char* path, const book_index_cache_header_t* expected, bool persistent) {
    SHELF_PERF_SCOPE(perf,SP_INDEX_PROBE,0,0);
    if (!path || !expected) return NULL;
    FILE* file = fopen(path, "rb");
    if (!file) return NULL;
    book_index_cache_header_t found;
    bool ok = fread(&found, 1, sizeof(found), file) == sizeof(found) &&
        found.magic == expected->magic && found.version == expected->version &&
        found.source_size == expected->source_size && found.modified == expected->modified &&
        found.path_hash == expected->path_hash && (persistent || found.media_epoch == expected->media_epoch) &&
        expected->media_epoch == book_index_cache_file_epoch(expected->source_size, expected->modified);
    if (!ok) { fclose(file); return NULL; }
    perf.b=1;return file;
}

FILE* book_index_cache_open_read(const char* path, const book_index_cache_header_t* expected) {
    return cache_open_read(path, expected, false);
}

FILE* book_index_cache_open_persistent_read(const char* path, const book_index_cache_header_t* expected) {
    return cache_open_read(path, expected, true);
}

FILE* book_index_cache_open_write(const char* path, const book_index_cache_header_t* header,
                                  char* temp, size_t temp_cap) {
    if (!path || !header || !temp || !temp_cap) return NULL;
    if (mkdir("/sdcard/.readpico", 0777) && errno != EEXIST) return NULL;
    if (mkdir("/sdcard/.readpico/index", 0777) && errno != EEXIST) return NULL;
    int n = snprintf(temp, temp_cap, "%s.tmp", path);
    if (n <= 0 || (size_t)n >= temp_cap) return NULL;
    FILE* file = fopen(temp, "wb");
    if (!file) return NULL;
    if (fwrite(header, 1, sizeof(*header), file) != sizeof(*header)) {
        fclose(file); remove(temp); return NULL;
    }
    return file;
}

bool book_index_cache_finish_write(FILE* file, const char* temp, const char* path, bool payload_ok) {
    SHELF_PERF_SCOPE(perf,SP_INDEX_WRITE,0,0);
    if (!file || !temp || !path) return false;
    bool ok = payload_ok;
    if (ok && fflush(file) != 0) ok = false;
    if (fclose(file) != 0) ok = false;
    if (!ok) {
        remove(temp);
        return false;
    }
    remove(path);
    if (rename(temp, path) == 0){perf.b=1;return true;}
    remove(temp);
    return false;
}

// v2 防止旧封面误判继续影响 EPUB 正文。/ v2 invalidates older EPUB cover misclassifications.
#define LANGUAGE_CACHE_VERSION 2

bool book_index_cache_read_language(const char *source, content_language_t *language) {
    char path[112];
    book_index_cache_header_t key;
    if (!book_index_cache_prepare(source, "language", LANGUAGE_CACHE_VERSION, path, sizeof(path), &key)) return false;
    FILE *file = book_index_cache_open_read(path, &key);
    if (!file) return false;
    int value = fgetc(file);
    bool valid = value >= CONTENT_LANGUAGE_UNKNOWN && value <= CONTENT_LANGUAGE_COMPATIBLE &&
                 fgetc(file) == EOF && !ferror(file);
    fclose(file);
    if (valid) *language = (content_language_t)value;
    return valid;
}

void book_index_cache_write_language(const char *source, content_language_t language) {
    char path[112], temp[120];
    book_index_cache_header_t key;
    if (!book_index_cache_prepare(source, "language", LANGUAGE_CACHE_VERSION, path, sizeof(path), &key)) return;
    FILE *file = book_index_cache_open_write(path, &key, temp, sizeof(temp));
    if (file) (void)book_index_cache_finish_write(file, temp, path, fputc(language, file) != EOF);
}
