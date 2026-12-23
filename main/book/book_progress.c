/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 *
 * 版本化小端进度记录，以完整路径校验哈希碰撞。
 * Versioned little-endian progress records with full-path collision checks.
 *
 * 冻结：TF可用时写CRC双槽并读回；旧rp_books仅兼容读取，无TF时保存返回错误。
 * 不擦除分区、不覆盖碰撞书籍。为可靠最近阅读排序，
 * v2 改用持久序号，v1 仍可恢复但排序为 0；遗忘只清指定路径，部分失败允许重试。
 * Frozen: use verified CRC dual slots on SD; read legacy rp_books, returning save errors without SD.
 * Never erase partitions or overwrite collisions. Reliable recent ordering uses
 * persistent v2 sequences; v1 resumes with order zero. Forget only the given path, retrying partial failures.
 */
#include "book_progress.h"
#include "book_policy.h"
#include "book_store.h"
#include "book_progress_kv.h"
#include "book_recent_disk.h"
#include "book_shelf_disk.h"

#include <inttypes.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include "esp_log.h"
#include "nvs.h"

#define PATH_CAP BOOK_STORE_PATH_MAX
#define HEADER_SIZE 24
#define RECORD_CAP (HEADER_SIZE + PATH_CAP)
static const char* TAG = "book_progress";

// Serialize watch membership with media changes and transfer-side invalidation.
struct book_progress_watch {
    char path[PATH_CAP];
    atomic_bool invalidated;
    atomic_uint media_epoch;
    struct book_progress_watch* next;
};
static book_progress_watch_t* s_watches;

static bool path_valid(const char* path) {
    return path != NULL && path[0] != '\0' && strnlen(path, PATH_CAP) < PATH_CAP;
}

book_progress_watch_t* book_progress_watch_create(const char* path) {
    if (!path_valid(path)) return NULL;
    book_progress_watch_t* watch = malloc(sizeof(*watch));
    if (!watch) return NULL;
    strcpy(watch->path, path);
    atomic_init(&watch->invalidated, false);
    record_store_lock();
    atomic_init(&watch->media_epoch, record_store_media_epoch());
    watch->next = s_watches;
    s_watches = watch;
    record_store_unlock();
    return watch;
}

bool book_progress_watch_invalidated(const book_progress_watch_t* watch) {
    return watch && atomic_load(&watch->invalidated);
}

void book_progress_watch_rebind(book_progress_watch_t *watch) {
    if (watch) atomic_store(&watch->media_epoch, record_store_media_epoch());
}

void book_progress_watch_destroy(book_progress_watch_t* watch) {
    record_store_lock();
    book_progress_watch_t** p = &s_watches;
    while (*p && *p != watch) p = &(*p)->next;
    if (*p) { *p = watch->next; free(watch); }
    record_store_unlock();
}

static void make_key(const char* path, char key[11]) {
    uint32_t hash = UINT32_C(2166136261);
    for (const unsigned char* p = (const unsigned char*)path; *p; ++p) {
        hash = (hash ^ *p) * UINT32_C(16777619);
    }
    snprintf(key, 11, "b_%08" PRIx32, hash);
}

static uint32_t get32(const uint8_t* p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void put32(uint8_t* p, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) p[i] = (uint8_t)(value >> (8 * i));
}

esp_err_t book_progress_archive_conflict(const char *path, const book_progress_t *progress,
                                         uint64_t sample, int64_t modified) {
    if (!path_valid(path) || !progress || !book_text_size_valid(progress->px) || progress->pct > 100)
        return ESP_ERR_INVALID_ARG;
    // IFPC v1, all integers little-endian. The record-store wrapper adds a CRC.
    uint8_t data[40 + PATH_CAP] = {'I','F','P','C',1,progress->pct,progress->px,0};
    put32(data + 8, progress->file_size);
    put32(data + 12, progress->chapter);
    put32(data + 16, progress->byte_off);
    put32(data + 20, progress->last_open_s);
    put32(data + 24, (uint32_t)sample);
    put32(data + 28, (uint32_t)(sample >> 32));
    put32(data + 32, (uint32_t)modified);
    put32(data + 36, (uint32_t)((uint64_t)modified >> 32));
    const size_t path_bytes = strlen(path) + 1;
    memcpy(data + 40, path, path_bytes);
    char key[11];
    make_key(path, key);
    return records_archive_progress_conflict(key, data, 40 + path_bytes);
}

static bool record_valid(const uint8_t* data, size_t len) {
    if (len < HEADER_SIZE + 2 || len > RECORD_CAP || memcmp(data, "RPB", 3) != 0 ||
        (data[3] != 1 && data[3] != 2)) return false;
    size_t path_len = len - HEADER_SIZE;
    if (data[3] == 1 && (path_len > 160 || data[23] != 0)) return false;
    return ((size_t)data[22] | ((size_t)data[23] << 8)) == path_len &&
        strnlen((const char*)data + HEADER_SIZE, path_len) == path_len - 1;
}

static esp_err_t warn_error(esp_err_t err) {
    if (err != ESP_OK) ESP_LOGW(TAG, "progress persistence: %s", esp_err_to_name(err));
    return err;
}

static book_progress_t decode_progress(const uint8_t *data) {
    return (book_progress_t){
        .file_size = get32(data + 4), .chapter = (uint16_t)(data[8] | (data[9] << 8)),
        .byte_off = get32(data + 10), .px = data[14], .pct = data[15],
        .last_open_s = data[3] == 2 ? get32(data + 16) : 0,
    };
}

bool book_progress_load(const char* path, uint32_t size, book_progress_t* out) {
    if (!path_valid(path) || out == NULL) return false;
    progress_kv_handle_t h;
    if (progress_kv_open(NVS_READONLY, &h) != ESP_OK) return false;
    char key[11];
    make_key(path, key);
    uint8_t data[RECORD_CAP];
    size_t len = sizeof(data);
    esp_err_t err = progress_kv_get_blob(h, key, data, &len);
    progress_kv_close(h);
    if (err != ESP_OK || !record_valid(data, len) ||
        strcmp((const char*)data + HEADER_SIZE, path) != 0 || get32(data + 4) != size ||
        !book_text_size_valid(data[14]) || data[15] > 100) return false;
    *out = decode_progress(data);
    return true;
}

typedef struct { book_progress_visit_fn visit; void *ctx; } list_ctx_t;
static bool list_record(const char *key, nvs_type_t type, const void *raw, size_t len, void *ctx) {
    (void)key;
    const uint8_t *data=raw;
    if(type!=NVS_TYPE_BLOB || !record_valid(data,len) || !book_text_size_valid(data[14]) || data[15]>100) return true;
    book_progress_t value=decode_progress(data);
    list_ctx_t *state=ctx;
    return state->visit((const char*)data+HEADER_SIZE,&value,state->ctx);
}
esp_err_t book_progress_list(book_progress_visit_fn visit, void* ctx) {
    if(!visit) return ESP_ERR_INVALID_ARG;
    list_ctx_t state={visit,ctx};
    return warn_error(progress_kv_list(list_record,&state));
}

// 旧记录必须可识别且属于同一路径；损坏或未知版本也不盲目覆盖。
// Existing records must be recognized and owned by this path; preserve corrupt or unknown versions too.
static esp_err_t check_owner(progress_kv_handle_t h, const char* key, const char* path) {
    uint8_t data[RECORD_CAP];
    size_t len = sizeof(data);
    esp_err_t err = progress_kv_get_blob(h, key, data, &len);
    if (err == ESP_ERR_NVS_NOT_FOUND) return ESP_OK;
    if (err != ESP_OK) return err;
    return record_valid(data, len) && strcmp((const char*)data + HEADER_SIZE, path) == 0
        ? ESP_OK : ESP_ERR_INVALID_STATE;
}

esp_err_t book_progress_copy_for_move(const char *source,const char *target,uint32_t size){
    if(!path_valid(source)||!path_valid(target))return ESP_ERR_INVALID_ARG;
    char from[11],to[11];make_key(source,from);make_key(target,to);
    progress_kv_handle_t h;
    esp_err_t err=progress_kv_open(NVS_READWRITE,&h);
    if(err!=ESP_OK)return warn_error(err);
    uint8_t record[RECORD_CAP];size_t len=sizeof(record);
    err=progress_kv_get_blob(h,from,record,&len);
    if(err==ESP_ERR_NVS_NOT_FOUND)err=ESP_OK;
    else if(err==ESP_OK){
        if(!record_valid(record,len)||strcmp((const char *)record+HEADER_SIZE,source)||!strcmp(from,to))
            err=ESP_ERR_INVALID_STATE;
        else if(get32(record+4)==size&&book_text_size_valid(record[14])&&record[15]<=100){
            size_t path_len=strlen(target)+1;
            if(record[3]==1){record[3]=2;put32(record+16,0);}
            record[22]=(uint8_t)path_len;record[23]=(uint8_t)(path_len>>8);
            memcpy(record+HEADER_SIZE,target,path_len);
            uint8_t existing[RECORD_CAP];size_t existing_len=sizeof(existing);
            err=progress_kv_get_blob(h,to,existing,&existing_len);
            if(err==ESP_ERR_NVS_NOT_FOUND){
                book_recent_disk_invalidate();
                if (book_shelf_disk_book_path(source) || book_shelf_disk_book_path(target))
                    book_shelf_disk_invalidate();
                err=progress_kv_set_blob(h,to,record,HEADER_SIZE+path_len);
                if(err==ESP_OK)err=progress_kv_commit(h);
            }else if(err==ESP_OK&&(existing_len!=HEADER_SIZE+path_len||memcmp(existing,record,existing_len)))
                err=ESP_ERR_INVALID_STATE;
        }
    }
    if(err==ESP_OK){
        char last[PATH_CAP];size_t last_len=sizeof(last);
        err=progress_kv_get_str(h,"last",last,&last_len);
        if(err==ESP_ERR_NVS_NOT_FOUND)err=ESP_OK;
        else if(err==ESP_OK&&!strcmp(last,source)){
            err=progress_kv_set_str(h,"last",target);
            if(err==ESP_OK)err=progress_kv_commit(h);
        }
    }
    progress_kv_close(h);
    return warn_error(err);
}

static esp_err_t write_position(const char *path, const book_progress_t *progress,
                                uint32_t *sequence_out, bool restart) {
    if (!path_valid(path) || progress == NULL || !book_text_size_valid(progress->px) ||
        progress->pct > 100) return ESP_ERR_INVALID_ARG;
    uint8_t data[RECORD_CAP] = {'R', 'P', 'B', 2};
    put32(data + 4, progress->file_size);
    data[8] = (uint8_t)progress->chapter;
    data[9] = (uint8_t)(progress->chapter >> 8);
    put32(data + 10, progress->byte_off);
    data[14] = progress->px;
    data[15] = progress->pct;
    size_t path_len = strlen(path) + 1;
    data[22] = (uint8_t)path_len;
    data[23] = (uint8_t)(path_len >> 8);
    memcpy(data + HEADER_SIZE, path, path_len);
    char key[11];
    make_key(path, key);
    progress_kv_handle_t h;
    esp_err_t err = progress_kv_open(NVS_READWRITE, &h);
    if (err != ESP_OK) return warn_error(err);
    err = check_owner(h, key, path);
    uint32_t sequence = 0;
    if (err == ESP_OK) {
        err = progress_kv_get_u32(h, "seq", &sequence);
        if (err == ESP_ERR_NVS_NOT_FOUND) err = ESP_OK;
    }
    if (err == ESP_OK && sequence == UINT32_MAX) err = ESP_ERR_INVALID_STATE;
    // 先提交序号预留，再写进度；失败可留空洞，但重启后不能倒序。
    // Commit the sequence reservation before progress; failures may leave gaps, never reverse order after restart.
    if (err == ESP_OK) err = progress_kv_set_u32(h, "seq", ++sequence);
    if (err == ESP_OK) err = progress_kv_commit(h);
    put32(data + 16, sequence);
    if (err == ESP_OK && restart) {
        // 已同步并验证的新槽在 rename 成功时生效。/ The synced and verified slot becomes active when rename succeeds.
        err = progress_kv_set_blob_staged(h, key, data, HEADER_SIZE + path_len);
    } else if (err == ESP_OK) {
        err = progress_kv_set_blob(h, key, data, HEADER_SIZE + path_len);
        if (err == ESP_OK) err = progress_kv_commit(h);
    }
    progress_kv_close(h);
    if (err == ESP_OK && sequence_out) *sequence_out = sequence;
    return warn_error(err);
}

esp_err_t book_progress_save_with_sequence(const char *path, const book_progress_t *progress, uint32_t *sequence_out) {
    return write_position(path, progress, sequence_out, false);
}

esp_err_t book_progress_restart(const char *path, const book_progress_t *progress, uint32_t *sequence_out) {
    return write_position(path, progress, sequence_out, true);
}

esp_err_t book_progress_save(const char* path, const book_progress_t* progress) {
    return book_progress_save_with_sequence(path, progress, NULL);
}

esp_err_t book_progress_clear(const char* path) {
    if (!path_valid(path)) return ESP_ERR_INVALID_ARG;
    char key[11];
    make_key(path, key);
    progress_kv_handle_t h;
    esp_err_t err = progress_kv_open(NVS_READWRITE, &h);
    if (err != ESP_OK) return warn_error(err);
    err = check_owner(h, key, path);
    if (err == ESP_OK) err = progress_kv_erase_key(h, key);
    if (err == ESP_ERR_NVS_NOT_FOUND) err = ESP_OK;
    if (err == ESP_OK) err = progress_kv_commit(h);
    progress_kv_close(h);
    return warn_error(err);
}

esp_err_t book_progress_retire_conflict(const char *path, const book_progress_t *known,
                                       uint64_t sample, int64_t modified) {
    if (!path_valid(path) || !known) return ESP_ERR_INVALID_ARG;
    record_store_lock();
    progress_kv_handle_t h;
    esp_err_t err = progress_kv_open(NVS_READWRITE, &h);
    if (err == ESP_OK) {
        char key[11];
        make_key(path,key);
        uint8_t data[RECORD_CAP];
        size_t len = sizeof(data);
        err = progress_kv_get_blob(h,key,data,&len);
        if (err == ESP_ERR_NVS_NOT_FOUND) err = ESP_OK;
        else if (err == ESP_OK && (!record_valid(data,len) || strcmp((const char*)data+HEADER_SIZE,path)))
            err = ESP_ERR_INVALID_RESPONSE;
        else if (err == ESP_OK) {
            book_progress_t current = decode_progress(data);
            if (book_progress_same_position(&current,known)) {
                err = book_progress_archive_conflict(path,&current,sample,modified);
                if (err == ESP_OK) err = progress_kv_erase_key(h,key);
                if (err == ESP_OK) err = progress_kv_commit(h);
            }
        }
        progress_kv_close(h);
    }
    record_store_unlock();
    return warn_error(err);
}

esp_err_t book_progress_forget(const char* path) {
    if (!path_valid(path)) return ESP_ERR_INVALID_ARG;
    record_store_lock();
    const uint32_t epoch = record_store_media_epoch();
    for (book_progress_watch_t* watch = s_watches; watch; watch = watch->next)
        if (atomic_load(&watch->media_epoch) == epoch && !strcmp(watch->path, path))
            atomic_store(&watch->invalidated, true);
    record_store_unlock();
    char key[11];
    make_key(path, key);
    progress_kv_handle_t h;
    esp_err_t err = progress_kv_open(NVS_READWRITE, &h);
    if (err != ESP_OK) return warn_error(err);
    err = check_owner(h, key, path);
    char last[PATH_CAP];
    size_t len = sizeof(last);
    bool matching_last = false;
    if (err == ESP_OK) {
        err = progress_kv_get_str(h, "last", last, &len);
        if (err == ESP_ERR_NVS_NOT_FOUND) err = ESP_OK;
        else if (err == ESP_OK) matching_last = strcmp(last, path) == 0;
    }
    // 先移除自动恢复入口；失败不继续清进度，重试也不会波及其他书。
    // Remove automatic resume first; on failure retain progress, and retries never touch other books.
    if (err == ESP_OK && matching_last) {
        err = progress_kv_erase_key(h, "last");
        if (err == ESP_ERR_NVS_NOT_FOUND) err = ESP_OK;
        if (err == ESP_OK) err = progress_kv_commit(h);
    }
    if (err == ESP_OK) err = progress_kv_erase_key(h, key);
    if (err == ESP_ERR_NVS_NOT_FOUND) err = ESP_OK;
    if (err == ESP_OK) err = progress_kv_commit(h);
    progress_kv_close(h);
    return warn_error(err);
}

bool book_progress_last_path(char* out, size_t cap) {
    if (out == NULL || cap == 0) return false;
    out[0] = '\0';
    progress_kv_handle_t h;
    if (progress_kv_open(NVS_READONLY, &h) != ESP_OK) return false;
    size_t len = cap;
    esp_err_t err = progress_kv_get_str(h, "last", out, &len);
    progress_kv_close(h);
    if (err != ESP_OK || !path_valid(out)) {
        out[0] = '\0';
        return false;
    }
    return true;
}

esp_err_t book_progress_set_last_path(const char* path) {
    if (path == NULL || strnlen(path, PATH_CAP) >= PATH_CAP) return ESP_ERR_INVALID_ARG;
    progress_kv_handle_t h;
    esp_err_t err = progress_kv_open(NVS_READWRITE, &h);
    if (err != ESP_OK) return warn_error(err);
    err = progress_kv_set_str(h, "last", path);
    if (err == ESP_OK) err = progress_kv_commit(h);
    progress_kv_close(h);
    return warn_error(err);
}
