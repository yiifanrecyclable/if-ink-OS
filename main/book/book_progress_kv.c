/*
 * SPDX-FileCopyrightText: 2026 ifRecyclable
 * SPDX-License-Identifier: Apache-2.0
 *
 * 阅读进度使用TF卡上的CRC双槽，每次关闭、同步并读回后才确认成功。
 * Progress uses CRC-checked SD dual slots; acknowledge only after flush, sync, close and readback.
 *
 * 冻结：本次为修复内部NVS不可写时进度丢失，TF可用时不再写NVS。
 * 不挂载/格式化卡，不擦除NVS分区；无TF时旧NVS只读，写入显式失败以免再次挤满。
 * Frozen: fix progress loss when internal NVS is unwritable by writing SD whenever available.
 * Never mount/format cards or erase NVS partitions; without SD, legacy NVS remains read-only to avoid refilling it.
 */
#include "book_progress_kv.h"
#include "book_recent_disk.h"
#include "book_shelf_disk.h"
#include "record_store.h"
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdatomic.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define KV_DIR "/sdcard/.readpico/progress"
#define KV_MAX 312
#define KV_HEAD 24
static const char *const legacy_ns = "rp_books";
static atomic_uint s_progress_revision;
unsigned progress_kv_revision(void) { return atomic_load(&s_progress_revision); }

typedef struct {
    bool exists, valid, deleted;
    uint32_t generation;
    nvs_type_t type;
    size_t len;
    uint8_t data[KV_MAX];
} slot_t;

static uint32_t read32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1]<<8 | (uint32_t)p[2]<<16 | (uint32_t)p[3]<<24;
}
static void write32(uint8_t *p, uint32_t v) { for (unsigned i=0;i<4;++i) p[i]=(uint8_t)(v>>(8*i)); }
static uint32_t crc_step(uint32_t c, const uint8_t *p, size_t n) {
    while(n--) { c^=*p++; for(unsigned i=0;i<8;++i) c=(c>>1) ^ (UINT32_C(0xedb88320)&(0-(c&1))); }
    return c;
}
static uint32_t checksum(const uint8_t *head, const uint8_t *data, size_t len) {
    return ~crc_step(crc_step(UINT32_MAX,head,16),data,len);
}
static bool key_valid(const char *key) {
    if (!key) return false;
    if (!strcmp(key,"seq") || !strcmp(key,"last") || !strcmp(key,"legacy_off")) return true;
    if (strlen(key)!=10 || key[0]!='b' || key[1]!='_') return false;
    for(unsigned i=2;i<10;++i) if(!((key[i]>='0'&&key[i]<='9')||(key[i]>='a'&&key[i]<='f'))) return false;
    return true;
}
static bool sd_ready(void) {
    struct stat st;
    return record_store_ready() && stat("/sdcard",&st)==0 && S_ISDIR(st.st_mode);
}
static bool directory(const char *path) {
    if(mkdir(path,0755)==0) return true;
    struct stat st;
    return errno==EEXIST && stat(path,&st)==0 && S_ISDIR(st.st_mode);
}
static void slot_path(const char *key, int slot, char out[96]) {
    snprintf(out,96,KV_DIR "/%s.%c",key,slot?'b':'a');
}
static slot_t read_slot_path(const char *path) {
    slot_t value={0};
    FILE *f=fopen(path,"rb");
    if(!f) { value.exists=errno!=ENOENT; return value; }
    value.exists=true;
    uint8_t bytes[KV_HEAD+KV_MAX]; size_t n=fread(bytes,1,sizeof(bytes),f);
    bool good=!ferror(f) && fgetc(f)==EOF && !ferror(f);
    if(fclose(f)!=0) good=false;
    if(!good || n<KV_HEAD || memcmp(bytes,"IFP1",4) || bytes[4]!=1 || bytes[6]>1 || bytes[7] ||
       read32(bytes+20) || read32(bytes+12)>KV_MAX || n!=KV_HEAD+read32(bytes+12) ||
       !read32(bytes+8) || read32(bytes+16)!=checksum(bytes,bytes+KV_HEAD,n-KV_HEAD)) return value;
    value.type=(nvs_type_t)bytes[5]; value.deleted=bytes[6]!=0; value.len=n-KV_HEAD;
    if((value.type!=NVS_TYPE_BLOB && value.type!=NVS_TYPE_STR && value.type!=NVS_TYPE_U32) ||
       (value.deleted && value.len) || (!value.deleted && (!value.len ||
       (value.type==NVS_TYPE_U32 && value.len!=4) ||
       (value.type==NVS_TYPE_STR && (bytes[n-1] || strnlen((char*)bytes+KV_HEAD,value.len)!=value.len-1))))) return value;
    value.valid=true; value.generation=read32(bytes+8);
    memcpy(value.data,bytes+KV_HEAD,value.len); return value;
}
static slot_t read_slot(const char *key, int index) {
    char path[96];
    slot_path(key, index, path);
    return read_slot_path(path);
}
static int newest(const slot_t slots[2]) {
    if(!slots[0].valid) return slots[1].valid?1:-1;
    if(!slots[1].valid) return 0;
    return slots[1].generation>slots[0].generation?1:0;
}
static bool legacy_disabled(void) {
    slot_t slots[2]={read_slot("legacy_off",0),read_slot("legacy_off",1)};
    // 标记损坏时也不回读已被恢复操作取代的旧库。/ Fail closed if the restore marker is corrupt.
    return slots[0].exists || slots[1].exists;
}
static esp_err_t sd_write_mode(const char *key, nvs_type_t type, const void *data, size_t len,
                               bool deleted, bool staged) {
    if(!sd_ready())return ESP_ERR_INVALID_STATE;
    if(!directory("/sdcard/.readpico")||!directory(KV_DIR))return ESP_FAIL;
    if(!key_valid(key) || len>KV_MAX || (!deleted && (!data || !len))) return ESP_ERR_INVALID_ARG;
    slot_t slots[2]={read_slot(key,0),read_slot(key,1)};
    int old=newest(slots), target=old<0?0:1-old;
    if(old>=0 && slots[old].generation==UINT32_MAX) return ESP_ERR_INVALID_STATE;
    uint32_t generation=old<0?1:slots[old].generation+1;
    // 删除同时覆盖两槽，成功返回后损坏任一副本也不复活旧进度。
    // Mirror tombstones so losing either slot after success cannot resurrect old progress.
    for(unsigned pass=0;pass<(deleted?2u:1u);++pass) {
        uint8_t bytes[KV_HEAD+KV_MAX]={ 'I','F','P','1',1,(uint8_t)type,(uint8_t)deleted,0 };
        write32(bytes+8,generation); write32(bytes+12,(uint32_t)len);
        if(len) memcpy(bytes+KV_HEAD,data,len);
        write32(bytes+16,checksum(bytes,bytes+KV_HEAD,len));
        char path[96]; slot_path(key,target,path);
        // 重读先核验临时文件，仅在成功时替换非当前槽。/ Validate a restart in a temporary file before replacing the inactive slot.
        char temp[100];
        if (staged) snprintf(temp, sizeof(temp), "%s.tmp", path);
        const char *destination = staged ? temp : path;
        FILE *f=fopen(destination,"wb"); if(!f) return ESP_FAIL;
        // 普通存盘即使回读失败，也可能改变下次读到的数据。/ An ordinary write may change subsequent reads despite failed verification.
        if (!staged) atomic_fetch_add(&s_progress_revision,1);
        bool ok=fwrite(bytes,1,KV_HEAD+len,f)==KV_HEAD+len;
        if(fflush(f)!=0) ok=false;
        if(fsync(fileno(f))!=0) ok=false;
        if(fclose(f)!=0) ok=false;
        slot_t verified=read_slot_path(destination);
        ok = ok && verified.valid && verified.generation == generation && verified.type == type &&
             verified.deleted == deleted && verified.len == len && (!len || !memcmp(verified.data, data, len));
        if (staged) {
            if (ok && rename(temp, path) != 0) {
                // FAT 可能拒绝覆盖非当前槽；当前有效槽始终保留。
                // FAT may reject replacing the inactive slot. Leave the current valid slot intact.
                ok = errno == EEXIST && unlink(path) == 0 && rename(temp, path) == 0;
            }
            if (!ok) (void)unlink(temp);
            else atomic_fetch_add(&s_progress_revision, 1);
        }
        if (!ok) return ESP_FAIL;
        target=1-target;
    }
    return ESP_OK;
}
static esp_err_t sd_write(const char *key, nvs_type_t type, const void *data, size_t len, bool deleted) {
    return sd_write_mode(key, type, data, len, deleted, false);
}
static esp_err_t impl_progress_kv_open(int mode, progress_kv_handle_t *out) {
    if(!out) return ESP_ERR_INVALID_ARG;
    *out=(progress_kv_handle_t){.sd=sd_ready()};
    if(mode==NVS_READWRITE&&!out->sd)return ESP_ERR_INVALID_STATE;
    if(!out->sd) return nvs_open(legacy_ns,mode,&out->legacy);
    esp_err_t token=records_open("rp_books",mode,&out->media_token);if(token!=ESP_OK)return token;
    if(mode==NVS_READWRITE && (!directory("/sdcard/.readpico") || !directory(KV_DIR))) return ESP_FAIL;
    return ESP_OK;
}
static void impl_progress_kv_close(progress_kv_handle_t h) { if(!h.sd) nvs_close(h.legacy); }
static esp_err_t legacy_get(const char *key, nvs_type_t type, void *out, size_t *len) {
    nvs_handle_t h; esp_err_t err=nvs_open(legacy_ns,NVS_READONLY,&h); if(err!=ESP_OK) return err;
    if(type==NVS_TYPE_U32) {
        // NVS使用对齐的整数，枚举的字节缓冲不保证整数对齐。/ Use an aligned integer, not an arbitrarily aligned export buffer.
        uint32_t value=0; err=nvs_get_u32(h,key,&value);
        if(err==ESP_OK) {
            if(out && *len<4) err=ESP_ERR_NVS_INVALID_LENGTH;
            else if(out) memcpy(out,&value,4);
            *len=4;
        }
    }
    else if(type==NVS_TYPE_STR) err=nvs_get_str(h,key,out,len);
    else err=nvs_get_blob(h,key,out,len);
    nvs_close(h); return err;
}
static esp_err_t sd_get(const char *key, nvs_type_t type, void *out, size_t *len) {
    if(!sd_ready())return ESP_ERR_INVALID_STATE;
    if(!key_valid(key) || !len) return ESP_ERR_INVALID_ARG;
    slot_t slots[2]={read_slot(key,0),read_slot(key,1)}; int at=newest(slots);
    if(at<0) {
        if(slots[0].exists || slots[1].exists) return ESP_ERR_INVALID_STATE;
        return legacy_disabled()?ESP_ERR_NVS_NOT_FOUND:legacy_get(key,type,out,len);
    }
    slot_t *v=&slots[at];
    if(v->deleted) return ESP_ERR_NVS_NOT_FOUND;
    if(v->type!=type) return ESP_ERR_INVALID_STATE;
    if(out && *len<v->len) { *len=v->len; return ESP_ERR_NVS_INVALID_LENGTH; }
    if(out) memcpy(out,v->data,v->len);
    *len=v->len; return ESP_OK;
}
static esp_err_t impl_progress_kv_get_blob(progress_kv_handle_t h,const char *k,void *out,size_t *n) {
    if(h.sd&&(!sd_ready()||records_commit(h.media_token)!=ESP_OK))return ESP_ERR_INVALID_STATE;
    return h.sd?sd_get(k,NVS_TYPE_BLOB,out,n):nvs_get_blob(h.legacy,k,out,n);
}
static esp_err_t impl_progress_kv_get_str(progress_kv_handle_t h,const char *k,char *out,size_t *n) {
    if(h.sd&&(!sd_ready()||records_commit(h.media_token)!=ESP_OK))return ESP_ERR_INVALID_STATE;
    return h.sd?sd_get(k,NVS_TYPE_STR,out,n):nvs_get_str(h.legacy,k,out,n);
}
static esp_err_t impl_progress_kv_get_u32(progress_kv_handle_t h,const char *k,uint32_t *out) {
    size_t n=4;if(h.sd&&(!sd_ready()||records_commit(h.media_token)!=ESP_OK))return ESP_ERR_INVALID_STATE; return h.sd?sd_get(k,NVS_TYPE_U32,out,&n):nvs_get_u32(h.legacy,k,out);
}
static esp_err_t impl_progress_kv_set_blob(progress_kv_handle_t h,const char *k,const void *p,size_t n) {
    if(h.sd&&(!sd_ready()||records_commit(h.media_token)!=ESP_OK))return ESP_ERR_INVALID_STATE;
    return h.sd?sd_write(k,NVS_TYPE_BLOB,p,n,false):ESP_ERR_INVALID_STATE;
}
static esp_err_t impl_progress_kv_set_str(progress_kv_handle_t h,const char *k,const char *p) {
    if(h.sd&&(!sd_ready()||records_commit(h.media_token)!=ESP_OK))return ESP_ERR_INVALID_STATE;
    return h.sd?sd_write(k,NVS_TYPE_STR,p,strlen(p)+1,false):ESP_ERR_INVALID_STATE;
}
static esp_err_t impl_progress_kv_set_u32(progress_kv_handle_t h,const char *k,uint32_t v) {
    if(h.sd&&(!sd_ready()||records_commit(h.media_token)!=ESP_OK))return ESP_ERR_INVALID_STATE;
    return h.sd?sd_write(k,NVS_TYPE_U32,&v,4,false):ESP_ERR_INVALID_STATE;
}
static esp_err_t impl_progress_kv_erase_key(progress_kv_handle_t h,const char *k) {
    if(h.sd&&(!sd_ready()||records_commit(h.media_token)!=ESP_OK))return ESP_ERR_INVALID_STATE;
    if (!h.sd) return ESP_ERR_INVALID_STATE;
    book_recent_disk_invalidate();
    book_shelf_disk_invalidate();
    return sd_write(k,NVS_TYPE_BLOB,NULL,0,true);
}
static esp_err_t impl_progress_kv_commit(progress_kv_handle_t h) { return h.sd?(sd_ready()?records_commit(h.media_token):ESP_ERR_INVALID_STATE):ESP_ERR_INVALID_STATE; }

static bool entry_key(const char *name, char key[16], char *suffix) {
    size_t n=strlen(name); if(n<3 || n>=18 || name[n-2]!='.' || (name[n-1]!='a'&&name[n-1]!='b')) return false;
    memcpy(key,name,n-2); key[n-2]=0; *suffix=name[n-1];
    return key_valid(key) && strcmp(key,"legacy_off");
}
static esp_err_t impl_progress_kv_list(progress_kv_visit_fn visit,void *ctx) {
    if(!visit) return ESP_ERR_INVALID_ARG;
    bool sd=sd_ready(), more=true;
    if(sd) {
        DIR *d=opendir(KV_DIR); if(!d && errno!=ENOENT) return ESP_FAIL;
        if(d) {
            struct dirent *e;
            while(more && (e=readdir(d))) {
                char key[16], suffix; if(!entry_key(e->d_name,key,&suffix)) continue;
                slot_t slots[2];
                slots[0]=read_slot(key,0);
                if(suffix=='b' && slots[0].exists) continue;
                slots[1]=read_slot(key,1);
                int at=newest(slots);
                if(at<0||(slots[0].exists&&!slots[0].valid)||(slots[1].exists&&!slots[1].valid)){closedir(d);return ESP_ERR_INVALID_RESPONSE;}
                if(!slots[at].deleted) more=visit(key,slots[at].type,slots[at].data,slots[at].len,ctx);
            }
            if(closedir(d)!=0) return ESP_FAIL;
        }
        if(!more || legacy_disabled()) return ESP_OK;
    }
    nvs_iterator_t it=NULL;
    esp_err_t err=nvs_entry_find(NVS_DEFAULT_PART_NAME,legacy_ns,NVS_TYPE_ANY,&it);
    if(err==ESP_ERR_NVS_NOT_FOUND) return ESP_OK;
    if(err!=ESP_OK) return err;
    while(more && err==ESP_OK) {
        nvs_entry_info_t info;
        err=nvs_entry_info(it,&info); if(err!=ESP_OK) break;
        if(key_valid(info.key) && strcmp(info.key,"legacy_off")) {
            slot_t a={0},b={0}; if(sd) { a=read_slot(info.key,0); b=read_slot(info.key,1); }
            if(!a.exists && !b.exists) {
                uint8_t data[KV_MAX]; size_t n=sizeof(data);
                if(info.type==NVS_TYPE_U32) n=4;
                if((info.type==NVS_TYPE_BLOB||info.type==NVS_TYPE_STR||info.type==NVS_TYPE_U32)){
                    esp_err_t value_error=legacy_get(info.key,info.type,data,&n);
                    if(value_error!=ESP_OK){nvs_release_iterator(it);return value_error;}
                    more=visit(info.key,info.type,data,n,ctx);
                }
            }
        }
        if(more) err=nvs_entry_next(&it);
    }
    nvs_release_iterator(it);
    return err==ESP_ERR_NVS_NOT_FOUND?ESP_OK:err;
}
static esp_err_t impl_progress_kv_reset(void) {
    progress_kv_handle_t h; esp_err_t err=progress_kv_open(NVS_READWRITE,&h); if(err!=ESP_OK) return err;
    {
        book_recent_disk_invalidate();
        book_shelf_disk_invalidate();
        uint32_t one=1; err=sd_write("legacy_off",NVS_TYPE_U32,&one,4,false);
        DIR *d=err==ESP_OK?opendir(KV_DIR):NULL;
        if(err==ESP_OK && !d) err=ESP_FAIL;
        if(d) {
            struct dirent *e;
            while(err==ESP_OK && (e=readdir(d))) {
                char key[16],suffix;
                if(entry_key(e->d_name,key,&suffix)) err=sd_write(key,NVS_TYPE_BLOB,NULL,0,true);
            }
            if(closedir(d)!=0 && err==ESP_OK) err=ESP_FAIL;
        }
    }
    progress_kv_close(h); return err;
}

static esp_err_t impl_progress_kv_migration_copy(const char *key,nvs_type_t type,const void *value,size_t bytes,records_validate_fn validate){
    if(!sd_ready()||!key_valid(key))return ESP_ERR_INVALID_STATE;
    slot_t v[2]={read_slot(key,0),read_slot(key,1)};
    if((v[0].exists&&!v[0].valid)||(v[1].exists&&!v[1].valid))return ESP_ERR_INVALID_RESPONSE;
    int at=newest(v);esp_err_t err=ESP_OK;
    if(at<0) {
        book_recent_disk_invalidate();
        book_shelf_disk_invalidate();
        bool disabled=legacy_disabled();
        err=sd_write(key,type,disabled?NULL:value,disabled?0:bytes,disabled);
    }
    if(err!=ESP_OK)return err;
    v[0]=read_slot(key,0);v[1]=read_slot(key,1);
    at=newest(v);
    if(at<0||(v[0].exists&&!v[0].valid)||(v[1].exists&&!v[1].valid))return ESP_ERR_INVALID_RESPONSE;
    return v[at].deleted||(validate&&validate("rp_books",(uint8_t)v[at].type,key,v[at].data,v[at].len))?ESP_OK:ESP_ERR_INVALID_RESPONSE;
}

// 与迁移共用存储锁。/ Share the storage lock with migration.
esp_err_t progress_kv_open(int mode, progress_kv_handle_t *out){record_store_lock();esp_err_t result=impl_progress_kv_open(mode,out);record_store_unlock();return result;}
void progress_kv_close(progress_kv_handle_t h){record_store_lock();impl_progress_kv_close(h);record_store_unlock();}
esp_err_t progress_kv_get_blob(progress_kv_handle_t h, const char *key, void *out, size_t *len){record_store_lock();esp_err_t result=impl_progress_kv_get_blob(h,key,out,len);record_store_unlock();return result;}
esp_err_t progress_kv_get_str(progress_kv_handle_t h, const char *key, char *out, size_t *len){record_store_lock();esp_err_t result=impl_progress_kv_get_str(h,key,out,len);record_store_unlock();return result;}
esp_err_t progress_kv_get_u32(progress_kv_handle_t h, const char *key, uint32_t *out){record_store_lock();esp_err_t result=impl_progress_kv_get_u32(h,key,out);record_store_unlock();return result;}
esp_err_t progress_kv_set_blob(progress_kv_handle_t h, const char *key, const void *data, size_t len){record_store_lock();esp_err_t result=impl_progress_kv_set_blob(h,key,data,len);record_store_unlock();return result;}
esp_err_t progress_kv_set_blob_staged(progress_kv_handle_t h, const char *key, const void *data, size_t len) {
    record_store_lock();
    esp_err_t err = h.sd && sd_ready() && records_commit(h.media_token) == ESP_OK
        ? sd_write_mode(key, NVS_TYPE_BLOB, data, len, false, true) : ESP_ERR_INVALID_STATE;
    record_store_unlock();
    return err;
}
esp_err_t progress_kv_set_str(progress_kv_handle_t h, const char *key, const char *data){record_store_lock();esp_err_t result=impl_progress_kv_set_str(h,key,data);record_store_unlock();return result;}
esp_err_t progress_kv_set_u32(progress_kv_handle_t h, const char *key, uint32_t data){record_store_lock();esp_err_t result=impl_progress_kv_set_u32(h,key,data);record_store_unlock();return result;}
esp_err_t progress_kv_erase_key(progress_kv_handle_t h, const char *key){record_store_lock();esp_err_t result=impl_progress_kv_erase_key(h,key);record_store_unlock();return result;}
esp_err_t progress_kv_commit(progress_kv_handle_t h){record_store_lock();esp_err_t result=impl_progress_kv_commit(h);record_store_unlock();return result;}
esp_err_t progress_kv_list(progress_kv_visit_fn visit, void *ctx){record_store_lock();esp_err_t result=impl_progress_kv_list(visit,ctx);record_store_unlock();return result;}
esp_err_t progress_kv_reset(void){record_store_lock();esp_err_t result=impl_progress_kv_reset();record_store_unlock();return result;}
esp_err_t progress_kv_migration_copy(const char *key,nvs_type_t type,const void *value,size_t bytes,records_validate_fn validate){record_store_lock();esp_err_t result=impl_progress_kv_migration_copy(key,type,value,bytes,validate);record_store_unlock();return result;}
