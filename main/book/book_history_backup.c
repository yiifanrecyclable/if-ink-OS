/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 *
 * 中文：流式备份书签、收藏、书名和内容偏好；跳过续读进度和阅读统计。
 * English: Stream bookmarks, favorites, titles and content preferences, excluding progress and statistics.
 */
#include "book_history_backup.h"
#include "book_policy.h"
#include "content_library.h"
#include <stdlib.h>
#include <string.h>
#include <stddef.h>
#include "nvs.h"
#include "record_store.h"
#include "book_bookmarks.h"

#define HISTORY_MAX_RECORDS 512
#define HISTORY_MAX_VALUE 4096
#define HISTORY_RECORD_HEADER 20

static const char *const namespaces[] = {
    "rp_books", "rp_ticket", "rp_marks", "rp_favs", "rp_titles", "rp_shelf", "if_content", "rp_input"
};
enum { BACKUP_FIRST_NON_PROGRESS_NS = 2 };

static uint32_t hash_bytes(uint32_t hash, const void *data, size_t len) {
    const uint8_t *bytes = data;
    for (size_t i = 0; i < len; ++i) hash = (hash ^ bytes[i]) * UINT32_C(16777619);
    return hash;
}

static bool book_key(const char *key, char prefix) {
    if (key[0] != prefix || key[1] != '_' || strlen(key) != 10) return false;
    for (int i = 2; i < 10; ++i)
        if (!((key[i] >= '0' && key[i] <= '9') || (key[i] >= 'a' && key[i] <= 'f'))) return false;
    return true;
}

static bool valid_record(unsigned ns, uint8_t type, const char *key, const uint8_t *data, size_t len) {
    if (ns >= sizeof(namespaces) / sizeof(namespaces[0]) || !key[0] ||
        strnlen(key, 16) == 16 || !len || len > HISTORY_MAX_VALUE) return false;
    if(ns==7)return record_store_content_key("rp_input",key)&&type==NVS_TYPE_U8&&len==1&&data[0]==1;
    if (ns == 0) {
        if (!strcmp(key, "seq")) return type == NVS_TYPE_U32 && len == 4;
        if (!strcmp(key, "last")) return type == NVS_TYPE_STR && len >= 1 &&
            data[len - 1] == 0 && strnlen((const char *)data, len) == len - 1;
        return book_key(key, 'b') && type == NVS_TYPE_BLOB && len >= 26 &&
            len <= 24 + 288 && !memcmp(data, "RPB", 3) && (data[3] == 1 || data[3] == 2) &&
            ((size_t)data[22] | ((size_t)data[23] << 8)) == len - 24 &&
            strnlen((const char *)data + 24, len - 24) == len - 25;
    }
    if (ns == 1) {
        uint32_t magic = 0;
        if (len >= 4) memcpy(&magic, data, 4);
        if (!strcmp(key, "stats")) return type == NVS_TYPE_BLOB && len == 32 && magic == UINT32_C(0x52505431);
        if (!strcmp(key, "heatmap")) return type == NVS_TYPE_BLOB && len == 244 && magic == UINT32_C(0x52504831);
        return false;
    }
    if (ns == 2) {
        bool current = book_key(key, 'v');
        if ((!current && !book_key(key, 'm')) || type != NVS_TYPE_BLOB) return false;
        const char *path = bookmark_record_path(data, len, current);
        if (!path) return false;
        char expected[11];
        bookmark_key_for(path, current, expected);
        return !strcmp(key, expected);
    }
    if (ns == 3) return book_key(key, 'f') && type == NVS_TYPE_U8 && len == 1 && data[0] <= 1;
    if (ns == 4) return book_key(key, 't') && type == NVS_TYPE_BLOB && len >= 4;
    if(ns==6){
        if(!strcmp(key,"read_target")||!strcmp(key,"home_goal_a")||!strcmp(key,"home_goal_b"))
            return type==NVS_TYPE_U8&&len==1&&content_reading_target_valid(data[0]);
        if(!strcmp(key,"home_mod_a")||!strcmp(key,"home_mod_b"))return type==NVS_TYPE_U8&&len==1&&data[0]<HOME_WIDGET_COUNT;
        if(!strcmp(key,"home_week_a")||!strcmp(key,"home_week_b")||
           !strcmp(key,"home_lunar_a")||!strcmp(key,"home_lunar_b"))return type==NVS_TYPE_U8&&len==1&&data[0]<=1;
        if(!strcmp(key,"banner_v1")||!strcmp(key,"banner_b")){
            if(type!=NVS_TYPE_BLOB)return false;
            content_banner_config_t cfg;return content_banner_decode(data,len,&cfg);
        }
        if(!strcmp(key,"md_font")||!strcmp(key,"ex_font"))return type==NVS_TYPE_STR&&len<=CONTENT_MARKDOWN_FONT_BYTES&&
            data[len-1]==0&&strnlen((const char *)data,len)==len-1&&content_markdown_font_valid((const char *)data);
        if(!strcmp(key,"book_font_en")||!strcmp(key,"md_font_en")||!strcmp(key,"sys_font_en")||
           !strcmp(key,"book_font_vi"))return type==NVS_TYPE_STR&&
            len<=CONTENT_MARKDOWN_FONT_BYTES&&data[len-1]==0&&strnlen((const char *)data,len)==len-1&&
            (!strcmp(key,"sys_font_en")?content_english_system_font_valid((const char *)data):
                                         content_home_quote_font_valid((const char *)data));
        if(!strcmp(key,"ex_sizes"))return type==NVS_TYPE_BLOB&&content_excerpt_sizes_valid(data,len);
        if(!strcmp(key,"en_hyphen"))return type==NVS_TYPE_U8&&len==1&&data[0]<=1;
        if(!strcmp(key,"reader_weight"))return type==NVS_TYPE_U8&&len==1&&data[0]<=CONTENT_WEIGHT_HEAVY;
        if(key[0]=='w')return type==NVS_TYPE_BLOB&&content_reader_weight_record_valid(key,data,len);
        if(!strcmp(key,"md_layout_v1")||!strcmp(key,"ex_layout_v1")){
            content_document_layout_t layout;
            if(type!=NVS_TYPE_BLOB||len!=sizeof(layout))return false;
            memcpy(&layout,data,sizeof(layout));return content_document_layout_valid(&layout);
        }
        if(!strcmp(key,"md_sizes"))return type==NVS_TYPE_BLOB&&len==4&&content_markdown_sizes_valid(data);
        if(!strcmp(key,"quote_valign"))return type==NVS_TYPE_U8&&len==1&&content_home_quote_valign_valid(data[0]);
        if(!strcmp(key,"quote_align"))return type==NVS_TYPE_U8&&len==1&&content_home_quote_alignment_valid(data[0]);
        if(!strcmp(key,"quote_px"))return type==NVS_TYPE_U8&&len==1&&content_home_quote_size_valid(data[0]);
        if(!strcmp(key,"quote_font"))return type==NVS_TYPE_STR&&len<=CONTENT_HOME_QUOTE_FONT_BYTES&&
            data[len-1]==0&&strnlen((const char *)data,len)==len-1&&content_home_quote_font_valid((const char *)data);
        if(!strcmp(key,"home_quote"))return type==NVS_TYPE_STR&&len<=CONTENT_HOME_QUOTE_BYTES&&
            data[len-1]==0&&strnlen((const char *)data,len)==len-1&&content_home_quote_valid((const char *)data);
        if(book_key(key,'p'))return type==NVS_TYPE_STR&&len>1&&len<=288&&data[len-1]==0&&
            strnlen((const char *)data,len)==len-1&&content_book_pin_valid(key,(const char *)data);
        if(!strcmp(key,"books")||!strcmp(key,"docs"))return type==NVS_TYPE_U8&&len==1&&data[0]<=31;
        if(type!=NVS_TYPE_BLOB||len<9||len>sizeof(content_added_record_t))return false;
        content_added_record_t record={0};memcpy(&record,data,len);
        return content_added_record_valid(key,&record)&&
            len==offsetof(content_added_record_t,path)+strlen(record.path)+1;
    }
    // 新命名空间追加在末尾，旧备份的索引保持不变；完整路径与键必须属于同一本书。
    // Append the namespace to preserve legacy indices; the full path must match its hashed key.
    if (!book_key(key, 'h') || type != NVS_TYPE_STR || len < 2 || len > 288 ||
        data[0] != '/' || data[len - 1] != 0 || strnlen((const char *)data, len) != len - 1)
        return false;
    char expected[11];
    snprintf(expected, sizeof(expected), "h_%08lx",
             (unsigned long)hash_bytes(UINT32_C(2166136261), data, len - 1));
    return !strcmp(key, expected);
}

static esp_err_t read_value(records_handle_t h, const nvs_entry_info_t *info, uint8_t **value, size_t *len) {
    *value = NULL;
    *len = 0;
    esp_err_t err;
    if (info->type == NVS_TYPE_U8) *len = 1;
    else if (info->type == NVS_TYPE_U32) *len = 4;
    else if (info->type == NVS_TYPE_STR) err = records_get_str(h, info->key, NULL, len);
    else if (info->type == NVS_TYPE_BLOB) err = records_get_blob(h, info->key, NULL, len);
    else return ESP_ERR_INVALID_ARG;
    if ((info->type == NVS_TYPE_STR || info->type == NVS_TYPE_BLOB) && err != ESP_OK) return err;
    if (!*len || *len > HISTORY_MAX_VALUE) return ESP_ERR_INVALID_SIZE;
    *value = malloc(*len);
    if (!*value) return ESP_ERR_NO_MEM;
    if (info->type == NVS_TYPE_U8) err = records_get_u8(h, info->key, *value);
    else if (info->type == NVS_TYPE_U32) err = records_get_u32(h, info->key, (uint32_t *)*value);
    else if (info->type == NVS_TYPE_STR) err = records_get_str(h, info->key, (char *)*value, len);
    else err = records_get_blob(h, info->key, *value, len);
    if (err != ESP_OK) { free(*value); *value = NULL; }
    return err;
}

bool book_history_record_valid(const char *space,uint8_t type,const char *key,const void *value,size_t bytes){
    bool known=false;
    for(unsigned i=0;i<sizeof(namespaces)/sizeof(namespaces[0]);++i)
        if(!strcmp(space,namespaces[i]))known=valid_record(i,type,key,value,bytes);
    if(!known)return false;
    // 清退旧源前额外核对路径及哈希；旧备份格式仍保持兼容。/ Validate path/hash before retirement while retaining legacy backup compatibility.
    const uint8_t *v=value;const char *path=NULL;size_t path_cap=0;char prefix=0;
    if(!strcmp(space,"rp_books")&&key[0]=='b'){if(!book_text_size_valid(v[14])||v[15]>100||(v[3]==1&&bytes-24>160))return false;path=(const char*)v+24;path_cap=bytes-24;prefix='b';}
    if(!strcmp(space,"rp_titles")){
        if(bytes>416)return false;
        size_t n=strnlen(value,bytes);if(!n||n>=288||n+2>bytes)return false;
        size_t title=bytes-n-1;if(title>121||strnlen((const char*)v+n+1,title)!=title-1||title<2)return false;
        path=value;path_cap=n+1;prefix='t';
    }
    if(path){size_t n=strnlen(path,path_cap);if(!n||n==path_cap)return false;char expected[11];
        snprintf(expected,sizeof(expected),"%c_%08lx",prefix,(unsigned long)hash_bytes(UINT32_C(2166136261),path,n));
        if(strcmp(expected,key))return false;
    }
    return true;
}

typedef struct { FILE *file; uint32_t hash; uint16_t count; esp_err_t error; } backup_writer_t;
static bool backup_emit(backup_writer_t *writer, unsigned ns, uint8_t type, const char *key, const void *value, size_t len) {
    if(!valid_record(ns,type,key,value,len) || writer->count==HISTORY_MAX_RECORDS) {
        writer->error=ESP_ERR_INVALID_STATE; return false;
    }
    uint8_t head[HISTORY_RECORD_HEADER]={(uint8_t)ns,type};
    memcpy(head+2,key,strlen(key)); head[18]=(uint8_t)len; head[19]=(uint8_t)(len>>8);
    if(fwrite(head,1,sizeof(head),writer->file)!=sizeof(head) || fwrite(value,1,len,writer->file)!=len) {
        writer->error=ESP_FAIL; return false;
    }
    writer->hash=hash_bytes(writer->hash,head,sizeof(head));
    writer->hash=hash_bytes(writer->hash,value,len); ++writer->count; return true;
}
static esp_err_t impl_book_history_backup_write(FILE *file) {
    if(!file) return ESP_ERR_INVALID_ARG;
    // 新旧格式分开，旧固件不能把未导出的进度误当成空记录并清除。
    // Older firmware must reject the new format instead of treating excluded progress as empty.
    static const char magic[8]={'R','P','H','I','S','T','2',0};
    if(fwrite(magic,1,8,file)!=8) return ESP_FAIL;
    backup_writer_t writer={file,UINT32_C(2166136261),0,ESP_OK};
    for(unsigned ns=BACKUP_FIRST_NON_PROGRESS_NS;ns<sizeof(namespaces)/sizeof(namespaces[0]);++ns) {
        records_handle_t h; esp_err_t err=records_open(namespaces[ns],NVS_READONLY,&h);
        if(err==ESP_ERR_NVS_NOT_FOUND) continue;
        if(err!=ESP_OK) return err;
        records_iterator_t it=NULL; err=records_entry_find_in_handle(h,NVS_TYPE_ANY,&it);
        while(err==ESP_OK) {
            nvs_entry_info_t info; err=records_entry_info(it,&info);
            if(err!=ESP_OK){records_release_iterator(it);records_close(h);return err;}
            if(ns==7&&!record_store_content_key("rp_input",info.key)){err=records_entry_next(&it);continue;}
            uint8_t *value=NULL; size_t len=0; err=read_value(h,&info,&value,&len);
            if(err==ESP_OK && !backup_emit(&writer,ns,(uint8_t)info.type,info.key,value,len)) err=writer.error;
            free(value);
            // 读取失败不是迭代结束，不能把缺项封成完整备份。/ A value read error is not iterator exhaustion; never seal an incomplete backup.
            if(err!=ESP_OK){records_release_iterator(it);records_close(h);return err;}
            err=records_entry_next(&it);
        }
        records_release_iterator(it); records_close(h);
        if(err!=ESP_ERR_NVS_NOT_FOUND) return err;
    }
    uint8_t end[HISTORY_RECORD_HEADER]={0xff};
    uint8_t seal[6]={(uint8_t)writer.count,(uint8_t)(writer.count>>8),
        (uint8_t)writer.hash,(uint8_t)(writer.hash>>8),(uint8_t)(writer.hash>>16),(uint8_t)(writer.hash>>24)};
    return fwrite(end,1,sizeof(end),file)==sizeof(end) && fwrite(seal,1,sizeof(seal),file)==sizeof(seal)?ESP_OK:ESP_FAIL;
}

static esp_err_t read_stream(FILE *file, bool restore,uint32_t *seen) {
    char magic[8];
    if (fread(magic, 1, sizeof(magic), file) != sizeof(magic))
        return ESP_ERR_INVALID_RESPONSE;
    bool legacy = memcmp(magic, "RPHIST1", 8) == 0;
    if (!legacy && memcmp(magic, "RPHIST2", 8) != 0) return ESP_ERR_INVALID_RESPONSE;
    uint32_t hash = UINT32_C(2166136261);
    uint16_t count = 0;
    records_handle_t h = 0;
    int open_ns = -1;
    esp_err_t result = ESP_OK;
    for (;;) {
        uint8_t head[HISTORY_RECORD_HEADER];
        if (fread(head, 1, sizeof(head), file) != sizeof(head)) { result = ESP_ERR_INVALID_RESPONSE; break; }
        if (head[0] == 0xff) {
            for (unsigned i = 1; i < sizeof(head); ++i)
                if (head[i]) { result = ESP_ERR_INVALID_RESPONSE; break; }
            break;
        }
        unsigned ns = head[0];
        uint8_t type = head[1];
        if(seen&&ns<32)*seen|=1u<<ns;
        char key[16]; memcpy(key, head + 2, sizeof(key));
        size_t len = (size_t)head[18] | ((size_t)head[19] << 8);
        if (result != ESP_OK || ns >= sizeof(namespaces) / sizeof(namespaces[0]) ||
            (!legacy && ns < BACKUP_FIRST_NON_PROGRESS_NS) ||
            strnlen(key, sizeof(key)) == sizeof(key) || !len || len > HISTORY_MAX_VALUE ||
            count == HISTORY_MAX_RECORDS) { result = ESP_ERR_INVALID_RESPONSE; break; }
        uint8_t *value = malloc(len);
        if (!value) { result = ESP_ERR_NO_MEM; break; }
        if (fread(value, 1, len, file) != len || !valid_record(ns, type, key, value, len)) {
            free(value); result = ESP_ERR_INVALID_RESPONSE; break;
        }
        hash = hash_bytes(hash, head, sizeof(head));
        hash = hash_bytes(hash, value, len);
        ++count;
        if (restore && ns >= BACKUP_FIRST_NON_PROGRESS_NS) {
            if (open_ns != (int)ns) {
                if (open_ns >= 0) { result = records_commit(h); records_close(h); }
                open_ns = -1;
                if (result == ESP_OK) result = records_open(namespaces[ns], NVS_READWRITE, &h);
                if (result == ESP_OK) open_ns = (int)ns;
            }
            if (result == ESP_OK) {
                if (type == NVS_TYPE_U8) result = records_set_u8(h, key, value[0]);
                else if (type == NVS_TYPE_U32) { uint32_t v; memcpy(&v, value, 4); result = records_set_u32(h, key, v); }
                else if (type == NVS_TYPE_STR) result = records_set_str(h, key, (const char *)value);
                else result = records_set_blob(h, key, value, len);
            }
        }
        free(value);
        if (result != ESP_OK) break;
    }
    if (open_ns >= 0) {
        esp_err_t commit = result == ESP_OK ? records_commit(h) : result;
        records_close(h);
        if (result == ESP_OK) result = commit;
    }
    if (result != ESP_OK) return result;
    uint8_t seal[6];
    if (fread(seal, 1, sizeof(seal), file) != sizeof(seal)) return ESP_ERR_INVALID_RESPONSE;
    uint16_t stored_count = (uint16_t)seal[0] | (uint16_t)seal[1] << 8;
    uint32_t stored_hash = (uint32_t)seal[2] | (uint32_t)seal[3] << 8 |
                           (uint32_t)seal[4] << 16 | (uint32_t)seal[5] << 24;
    return stored_count == count && stored_hash == hash && fgetc(file) == EOF && !ferror(file)
        ? ESP_OK : ESP_ERR_INVALID_RESPONSE;
}

bool book_history_backup_validate(FILE *file) { return read_stream(file, false,NULL) == ESP_OK; }
static esp_err_t impl_book_history_backup_restore(FILE *file) {
    if (!file) return ESP_ERR_INVALID_ARG;
    long start = ftell(file);
    uint32_t seen=0;
    if (start < 0 || read_stream(file,false,&seen)!=ESP_OK || fseek(file, start, SEEK_SET))
        return ESP_ERR_INVALID_RESPONSE;
    // 仅替换纳入备份的命名空间；旧备份中的进度与打卡统计都跳过。
    // Replace only included namespaces. Skip progress and statistics even in legacy backups.
    for (unsigned ns = BACKUP_FIRST_NON_PROGRESS_NS; ns < sizeof(namespaces) / sizeof(namespaces[0]); ++ns) {
        if(ns==7&&!(seen&(1u<<7)))continue;
        records_handle_t h;
        esp_err_t err = records_open(namespaces[ns], NVS_READWRITE, &h);
        if (err != ESP_OK) return err;
        err = records_erase_all(h);
        if (err == ESP_OK) err = records_commit(h);
        records_close(h);
        if (err != ESP_OK) return err;
    }
    return read_stream(file, true,NULL);
}

esp_err_t book_history_backup_write(FILE *file){record_store_lock();esp_err_t err=impl_book_history_backup_write(file);record_store_unlock();return err;}

esp_err_t book_history_backup_restore(FILE *file){record_store_lock();esp_err_t err=impl_book_history_backup_restore(file);record_store_unlock();return err;}
