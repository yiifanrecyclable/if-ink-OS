/* SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 * 共享封面缓存按书架和前导页像素生成，保留原图比例。
 * Shared caches preserve each cover's aspect ratio and match the shelf and book intro bounds.
 */
#include "book_cover.h"
#include "book_index_cache.h"
#include "shelf_perf.h"
#include "book_cover_auto.h"
#include "book_epub.h"
#include "book_title.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <stddef.h>
#include <unistd.h>
#include "ui_font.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#ifdef ESP_PLATFORM
#include "esp_app_desc.h"
#endif

#ifdef __APPLE__
#include <CommonCrypto/CommonDigest.h>
typedef CC_SHA256_CTX cover_digest_t;
static bool cover_digest_start(cover_digest_t *h){return CC_SHA256_Init(h)==1;}
static bool cover_digest_add(cover_digest_t *h,const void *p,size_t n){return n<=UINT32_MAX&&CC_SHA256_Update(h,p,(CC_LONG)n)==1;}
static bool cover_digest_finish(cover_digest_t *h,uint8_t out[32]){return CC_SHA256_Final(out,h)==1;}
static void cover_digest_abort(cover_digest_t *h){(void)h;}
#else
#include "psa/crypto.h"
typedef psa_hash_operation_t cover_digest_t;
static bool cover_digest_start(cover_digest_t *h){*h=psa_hash_operation_init();return psa_crypto_init()==PSA_SUCCESS&&psa_hash_setup(h,PSA_ALG_SHA_256)==PSA_SUCCESS;}
static bool cover_digest_add(cover_digest_t *h,const void *p,size_t n){return psa_hash_update(h,p,n)==PSA_SUCCESS;}
static bool cover_digest_finish(cover_digest_t *h,uint8_t out[32]){size_t n=0;return psa_hash_finish(h,out,32,&n)==PSA_SUCCESS&&n==32;}
static void cover_digest_abort(cover_digest_t *h){(void)psa_hash_abort(h);}
#endif

/* ---- 共享封面缓存 / Shared cover cache ---- */

#define COVER_CACHE_MAGIC UINT32_C(0x52435042)
#define COVER_CACHE_SCHEMA 3u
#define EPUB_COVER_EXTRACTOR_VERSION (1u << 16)

typedef struct {
    uint32_t magic, schema, render_version, width, height;
    uint64_t file_size;
    int64_t modified;
    uint64_t path_hash, text_hash;
    uint32_t media_epoch;
} cover_cache_header_t;

static uint64_t cover_hash(uint64_t hash, const char *text) {
    if (!text) text = "";
    for (const unsigned char *p = (const unsigned char *)text; *p; ++p)
        hash = (hash ^ *p) * UINT64_C(1099511628211);
    return (hash ^ 0xffu) * UINT64_C(1099511628211);
}

static bool cover_cache_key(const char *source, const char *title, const char *author,
                            char *path, size_t cap, cover_cache_header_t *header, book_cover_size_t size,
                            bool epub) {
    struct stat st;
    if (stat(source, &st) || !S_ISREG(st.st_mode) || st.st_size < 0) return false;
    uint64_t path_hash = cover_hash(UINT64_C(14695981039346656037), source);
    uint64_t text_hash = cover_hash(cover_hash(UINT64_C(14695981039346656037), title), author);
    unsigned width, height;
    book_cover_bounds(size, &width, &height);
    *header = (cover_cache_header_t){
        .magic = COVER_CACHE_MAGIC, .schema = COVER_CACHE_SCHEMA,
        // 旧 EPUB 会话缓存可能是自动封面；持久缓存仍按实际图像字节复用。
        // Old EPUB session entries may be generated; persistent covers still reuse verified image bytes.
        .render_version = BOOK_AUTO_COVER_VERSION | (epub ? EPUB_COVER_EXTRACTOR_VERSION : 0u),
        .width = width, .height = height,
        .file_size = (uint64_t)st.st_size, .modified = (int64_t)st.st_mtime,
        .path_hash = path_hash, .text_hash = text_hash, .media_epoch = book_index_cache_file_epoch(st.st_size, st.st_mtime),
    };
    return snprintf(path, cap, "/sdcard/.readpico/covers/%016llx-%ux%u-session.bin",
                    (unsigned long long)path_hash, (unsigned)header->width, (unsigned)header->height) < (int)cap;
}

static bool cover_cache_read(const char *path, const cover_cache_header_t *expected,
                             uint8_t *out, unsigned *width, unsigned *height) {
    SHELF_PERF_SCOPE(perf,SP_CACHE_PROBE,0,0);
    FILE *file = fopen(path, "rb");
    if (!file) return false;
    cover_cache_header_t found;
    bool ok = fread(&found, 1, sizeof(found), file) == sizeof(found) &&
              found.magic == expected->magic && found.schema == expected->schema &&
              found.media_epoch == expected->media_epoch && expected->media_epoch == book_index_cache_file_epoch(expected->file_size, expected->modified) &&
              found.render_version == expected->render_version &&
              found.width > 0 && found.width <= expected->width && found.height > 0 && found.height <= expected->height &&
              found.file_size == expected->file_size && found.modified == expected->modified &&
              found.path_hash == expected->path_hash && found.text_hash == expected->text_hash &&
              fread(out, 1, found.width * found.height, file) == found.width * found.height &&
              fgetc(file) == EOF;
    fclose(file);
    perf.b=ok;
    if (ok) { *width=found.width; *height=found.height; }
    return ok;
}

static void cover_cache_write(const char *path, const cover_cache_header_t *header,
                              const uint8_t *out) {
    SHELF_PERF_SCOPE(perf,SP_CACHE_WRITE,0,0);
    if (mkdir("/sdcard/.readpico", 0777) && errno != EEXIST) return;
    if (mkdir("/sdcard/.readpico/covers", 0777) && errno != EEXIST) return;
    char temp[128];
    if (snprintf(temp, sizeof(temp), "%s.tmp", path) >= (int)sizeof(temp)) return;
    FILE *file = fopen(temp, "wb");
    if (!file) return;
    bool ok = fwrite(header, 1, sizeof(*header), file) == sizeof(*header) &&
              fwrite(out, 1, header->width * header->height, file) == header->width * header->height;
    if (fclose(file)) ok = false;
    if (ok) {
        remove(path);
        if (!rename(temp, path)){perf.b=1;return;}
    }
    remove(temp);
}

// 持久封面只跳过图像解码，不跳过新会话的源封面核验；正文索引仍使用原epoch。
// Persistent artwork skips decoding, never fresh-session source validation or reader index epochs.
#define COVER_PERSIST_MAGIC UINT32_C(0x33504342)
#define COVER_PERSIST_SCHEMA 4u
#define COVER_PERSIST_STAMPED 5u
#define COVER_SOURCE_PATH_MAX 288
typedef struct {
    uint32_t magic,schema,template_version,width,height,size;
    uint8_t source_id[32];
    char source[COVER_SOURCE_PATH_MAX];
    uint8_t checksum[32];
} cover_persist_header_t;
_Static_assert(sizeof(cover_persist_header_t)==376,"Stable derived cover cache header");
typedef struct {
    uint64_t file_size, text_hash;
    int64_t modified;
    uint32_t render_version, reserved;
} cover_persist_stamp_t;

static bool cover_stamp_matches(const cover_persist_stamp_t *stamp, const cover_cache_header_t *key) {
    return stamp->file_size==key->file_size && stamp->text_hash==key->text_hash &&
           stamp->modified==key->modified && stamp->render_version==key->render_version && !stamp->reserved;
}

static bool cover_source_unchanged(const char *source,const cover_cache_header_t *key){
    struct stat st;
    return key->media_epoch==book_index_cache_file_epoch(key->file_size, key->modified)&&!stat(source,&st)&&S_ISREG(st.st_mode)&&
           st.st_size>=0&&(uint64_t)st.st_size==key->file_size&&(int64_t)st.st_mtime==key->modified;
}
static bool cover_persist_identity(const char *source,const char *title,const char *author,
                                    const uint8_t *image,size_t bytes,bool png,book_cover_size_t size,uint8_t out[32]){
    if(strncmp(source,"/sdcard/",8)||strlen(source)>=COVER_SOURCE_PATH_MAX)return false;
    // 少数字符依赖可更换TTF时只用原会话缓存，避免跨启动复用错误字体的模板。
    // Keep external-font-dependent generated covers session-local rather than reuse the wrong font.
    if(!image&&(!ui_font_has_text(title)||(author&&*author&&!ui_font_has_text(author))||!ui_font_has_text("…")))return false;
    cover_digest_t hash;bool ok=cover_digest_start(&hash);
    const uint8_t domain[]={COVER_PERSIST_SCHEMA,image?1:0,png?1:0,(uint8_t)size};
    // 前导页的原图和书架传来的作者字段无关；自动封面仍须核对文字。
    // Artwork for the intro is independent of the caller's author field; generated covers still validate text.
    if (size == BOOK_COVER_INTRO && image) title = author = "";
    const char *strings[]={source,title?title:"",author?author:""};
    if(ok)ok=cover_digest_add(&hash,domain,sizeof(domain));
    for(unsigned i=0;i<3&&ok;++i)ok=cover_digest_add(&hash,strings[i],strlen(strings[i])+1);
#ifdef ESP_PLATFORM
    // 模板使用固件内置字形，更新固件后重新生成；真实图片由渲染版本控制。
    // Generated art depends on bundled glyphs; retire it on firmware changes.
    if(ok&&!image)ok=cover_digest_add(&hash,esp_app_get_description()->app_elf_sha256,32);
#endif
    if(ok&&image)ok=cover_digest_add(&hash,image,bytes);
    if(ok)ok=cover_digest_finish(&hash,out);
    cover_digest_abort(&hash);return ok;
}
static bool cover_persist_path(const cover_cache_header_t *key,char path[120]){
    int n=snprintf(path,120,"/sdcard/.readpico/covers/%016llx-%ux%u-fit.bin",
        (unsigned long long)key->path_hash,(unsigned)key->width,(unsigned)key->height);
    return n>0&&n<120;
}
bool book_cover_fitted_file_exists(const char *source, book_cover_size_t size) {
    unsigned width, height;
    book_cover_bounds(size, &width, &height);
    cover_cache_header_t key = {.width=width, .height=height,
        .path_hash=cover_hash(UINT64_C(14695981039346656037), source)};
    char path[120];
    struct stat st;
    return cover_persist_path(&key, path) && !stat(path, &st) && S_ISREG(st.st_mode);
}
// out=NULL verifies an on-disk temporary without allocating another thumbnail.
static bool cover_persist_read_file(const char *path,const char *source,const uint8_t id[32],book_cover_size_t size,
                                    uint8_t *out,unsigned *width,unsigned *height,
                                    const cover_cache_header_t *key,bool *needs_stamp){
    FILE *f=fopen(path,"rb");if(!f)return false;
    cover_persist_header_t header;
    unsigned max_width, max_height;
    book_cover_bounds(size, &max_width, &max_height);
    bool ok=fread(&header,1,sizeof(header),f)==sizeof(header)&&
        header.magic==COVER_PERSIST_MAGIC&&(header.schema==COVER_PERSIST_SCHEMA||header.schema==COVER_PERSIST_STAMPED)&&
        header.template_version==BOOK_AUTO_COVER_VERSION&&header.size==(unsigned)size&&
        header.width>0&&header.width<=max_width&&header.height>0&&header.height<=max_height&&
        memchr(header.source,0,sizeof(header.source))&&!strcmp(header.source,source)&&
        (id?!memcmp(header.source_id,id,32):header.schema==COVER_PERSIST_STAMPED&&key);
    cover_digest_t hash;bool attempted=false;
    if(ok){attempted=true;ok=cover_digest_start(&hash)&&cover_digest_add(&hash,&header,offsetof(cover_persist_header_t,checksum));}
    uint8_t chunk[1024];size_t offset=0,bytes=ok?(size_t)header.width*header.height:0;
    while(ok&&offset<bytes){size_t n=bytes-offset;if(n>sizeof(chunk))n=sizeof(chunk);
        uint8_t *target=out?out+offset:chunk;
        ok=fread(target,1,n,f)==n&&cover_digest_add(&hash,target,n);offset+=n;
    }
    bool stamped=false;
    if(ok&&header.schema==COVER_PERSIST_STAMPED){
        cover_persist_stamp_t stamp;
        ok=fread(&stamp,1,sizeof(stamp),f)==sizeof(stamp)&&!stamp.reserved&&cover_digest_add(&hash,&stamp,sizeof(stamp));
        stamped=ok&&key&&cover_stamp_matches(&stamp,key);
    }
    uint8_t digest[32];
    if(ok)ok=(id||stamped)&&fgetc(f)==EOF&&!ferror(f)&&cover_digest_finish(&hash,digest)&&!memcmp(digest,header.checksum,32);
    if(attempted)cover_digest_abort(&hash);
    if(fclose(f))ok=false;
    if(ok&&needs_stamp)*needs_stamp=!stamped;
    if(ok&&out){*width=header.width;*height=header.height;}
    return ok;
}
static bool cover_persist_read(const char *path,const char *source,const uint8_t id[32],book_cover_size_t size,
                                uint8_t *out,unsigned *width,unsigned *height,
                                const cover_cache_header_t *key,bool *needs_stamp){
    SHELF_PERF_SCOPE(perf,SP_COVER_PERSIST_READ,size,0);
    bool ok=cover_persist_read_file(path,source,id,size,out,width,height,key,needs_stamp);perf.b=ok;return ok;
}
static bool cover_persist_write(const char *path,const char *source,const uint8_t id[32],book_cover_size_t size,
                                unsigned width,unsigned height,const uint8_t *out,const cover_cache_header_t *key){
    SHELF_PERF_SCOPE(perf,SP_COVER_PERSIST_WRITE,size,0);
    if(mkdir("/sdcard/.readpico",0777)&&errno!=EEXIST)goto failed;
    if(mkdir("/sdcard/.readpico/covers",0777)&&errno!=EEXIST)goto failed;
    cover_persist_header_t header={.magic=COVER_PERSIST_MAGIC,.schema=COVER_PERSIST_STAMPED,
        .template_version=BOOK_AUTO_COVER_VERSION,.width=width,.height=height,.size=size};
    memcpy(header.source_id,id,32);snprintf(header.source,sizeof(header.source),"%s",source);
    cover_persist_stamp_t stamp={.file_size=key->file_size,.text_hash=key->text_hash,
        .modified=key->modified,.render_version=key->render_version};
    cover_digest_t hash;bool ok=cover_digest_start(&hash);
    if(ok)ok=cover_digest_add(&hash,&header,offsetof(cover_persist_header_t,checksum))&&
             cover_digest_add(&hash,out,(size_t)width*height)&&cover_digest_add(&hash,&stamp,sizeof(stamp))&&
             cover_digest_finish(&hash,header.checksum);
    cover_digest_abort(&hash);if(!ok)goto failed;
    char temp[128];if(snprintf(temp,sizeof(temp),"%s.tmp",path)>=(int)sizeof(temp))goto failed;
    FILE *f=fopen(temp,"wb");if(!f)goto failed;
    ok=fwrite(&header,1,sizeof(header),f)==sizeof(header)&&fwrite(out,1,(size_t)width*height,f)==(size_t)width*height&&
       fwrite(&stamp,1,sizeof(stamp),f)==sizeof(stamp);
    if(ok&&fflush(f))ok=false;
    if(ok&&fsync(fileno(f)))ok=false;
    if(fclose(f))ok=false;
    if(ok)ok=cover_persist_read_file(temp,source,NULL,size,NULL,NULL,NULL,key,NULL);
    if(ok){if(remove(path)&&errno!=ENOENT)ok=false;}
    if(ok&&!rename(temp,path)){perf.b=1;return true;}
    (void)remove(temp);
failed:
    ESP_LOGW("book_cover","Derived cover cache write failed; artwork remains available");
    return false;
}

bool book_cover_load_startup_thumbnail(const char *path, const char *title, const char *author,
                                      book_cover_size_t size, uint8_t *out, unsigned *width, unsigned *height) {
    char canonical[256], session[120], persistent[120];
    cover_cache_header_t key;
    const char *ext=strrchr(path,'.');
    if (book_title_from_path(path,canonical,sizeof(canonical))) title=canonical;
    if (!title || !*title) return false;
    return cover_cache_key(path,title,author,session,sizeof(session),&key,size,ext&&!strcasecmp(ext,".epub")) &&
           cover_persist_path(&key,persistent) &&
           cover_persist_read(persistent,path,NULL,size,out,width,height,&key,NULL) &&
           cover_source_unchanged(path,&key);
}

// 只记已核对的缩略图身份，不存第二份像素；媒体或单书失效沿用同一套 epoch。
// Remember verified identities without a second pixel copy. Reuse the media and per-file epochs.
#define COVER_VERIFIED_COUNT 36
typedef struct {
    cover_cache_header_t key;
    uint8_t source_id[32];
} cover_verified_t;
static cover_verified_t s_verified[COVER_VERIFIED_COUNT];
static unsigned s_verified_next;

static bool cover_verified_read(const cover_cache_header_t *key, const char *source, book_cover_size_t size,
                                uint8_t *out, unsigned *width, unsigned *height) {
    for (size_t i = 0; i < COVER_VERIFIED_COUNT; ++i) {
        cover_verified_t *entry = &s_verified[i];
        const cover_cache_header_t *saved = &entry->key;
        if (saved->schema != key->schema || saved->media_epoch != key->media_epoch ||
            saved->width != key->width || saved->height != key->height ||
            saved->file_size != key->file_size || saved->modified != key->modified ||
            saved->path_hash != key->path_hash || saved->text_hash != key->text_hash)
            continue;
        SHELF_PERF_SCOPE(perf, SP_COVER_VERIFIED_HIT, size, 0);
        char path[120];
        bool ok = cover_persist_path(key, path) &&
                  cover_persist_read(path, source, entry->source_id, size, out, width, height,NULL,NULL) &&
                  cover_source_unchanged(source, key);
        if (!ok) entry->key.schema = 0;
        perf.b = ok;
        return ok;
    }
    return false;
}

static void cover_verified_note(const cover_cache_header_t *key, const uint8_t source_id[32]) {
    cover_verified_t *entry = &s_verified[s_verified_next];
    entry->key = *key;
    memcpy(entry->source_id, source_id, sizeof(entry->source_id));
    s_verified_next = (s_verified_next + 1) % COVER_VERIFIED_COUNT;
}

enum { COVER_WARM_JOBS = 12, COVER_WARM_RECENT = 16, COVER_WARM_DELAY_MS = 900 };
typedef struct {
    uint64_t path, size, text;
    int64_t modified;
    uint32_t epoch;
} cover_warm_identity_t;
typedef struct {
    cover_warm_identity_t identity;
    cover_cache_header_t key;
    char path[COVER_SOURCE_PATH_MAX], title[256], author[128];
    unsigned missing;
    bool verify_existing, failed;
} cover_warm_job_t;
static cover_warm_job_t *s_cover_jobs;
static unsigned s_cover_job_count, s_cover_recent_next;
static uint32_t s_cover_warm_epoch;
static cover_warm_identity_t s_cover_recent[COVER_WARM_RECENT];
static int64_t s_cover_warm_due;

static bool cover_warm_same(cover_warm_identity_t left, cover_warm_identity_t right) {
    return left.path == right.path && left.size == right.size && left.text == right.text &&
           left.modified == right.modified && left.epoch == right.epoch;
}

static void cover_warm_reset_on_epoch(void) {
    uint32_t epoch = book_index_cache_epoch();
    if (epoch == s_cover_warm_epoch) return;
    s_cover_warm_epoch = epoch;
    s_cover_job_count = 0;
    free(s_cover_jobs);
    s_cover_jobs = NULL;
}

static void cover_warm_enqueue(const char *path, const char *title, const char *author,
                               book_cover_size_t size, const cover_cache_header_t *key,
                               bool verify_existing) {
    if (strncmp(path, "/sdcard/", 8) || strlen(path) >= COVER_SOURCE_PATH_MAX) return;
    cover_warm_reset_on_epoch();
    const cover_warm_identity_t identity = {key->path_hash, key->file_size, key->text_hash,
                                            key->modified, key->media_epoch};
    for (unsigned i = 0; i < COVER_WARM_RECENT; ++i)
        if (cover_warm_same(s_cover_recent[i], identity)) return;
    for (unsigned i = 0; i < s_cover_job_count; ++i) {
        cover_warm_job_t *job = &s_cover_jobs[i];
        if (cover_warm_same(job->identity, identity)) {
            job->missing &= ~(1u << size);
            job->verify_existing |= verify_existing;
            return;
        }
    }
    if (s_cover_job_count == COVER_WARM_JOBS) return;
    if (!s_cover_jobs)
        s_cover_jobs = heap_caps_calloc(COVER_WARM_JOBS, sizeof(*s_cover_jobs), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_cover_jobs) return;
    if (!s_cover_job_count) s_cover_warm_due = 0;
    cover_warm_job_t *job = &s_cover_jobs[s_cover_job_count++];
    job->identity = identity;
    job->key = *key;
    job->verify_existing = verify_existing;
    job->failed = false;
    job->missing = ((1u << BOOK_COVER_SIZE_COUNT) - 1) & ~(1u << size);
    snprintf(job->path, sizeof(job->path), "%s", path);
    snprintf(job->title, sizeof(job->title), "%s", title);
    snprintf(job->author, sizeof(job->author), "%s", author ? author : "");
}

static bool load_fitted_gray(const char *path, const char *title, const char *author,
                             book_cover_size_t variant, uint8_t *out, bool allow_decode, bool warm,
                             bool *pending, unsigned *width, unsigned *height) {
    if (pending) *pending = false;
    if (!path || !*path || !out || !width || !height ||
        (unsigned)variant >= BOOK_COVER_SIZE_COUNT) return false;
    *width = *height = 0;
    char canonical_title[256];
    if (book_title_from_path(path, canonical_title, sizeof(canonical_title))) title = canonical_title;
    else if (!title || !*title) return false;
    char cache_path[120];
    cover_cache_header_t key;
    const char *ext=strrchr(path,'.');
    bool epub=ext&&!strcasecmp(ext,".epub");
    bool cacheable = cover_cache_key(path, title, author, cache_path, sizeof(cache_path), &key, variant, epub);
    if (!cacheable) return false;
    cover_cache_header_t artwork_key = key;
    if (variant == BOOK_COVER_INTRO) artwork_key.text_hash = 0;
    if (cover_verified_read(&artwork_key, path, variant, out, width, height) ||
        (artwork_key.text_hash != key.text_hash && cover_verified_read(&key, path, variant, out, width, height)) ||
        cover_cache_read(cache_path, &key, out, width, height)) {
        if (allow_decode && !warm) cover_warm_enqueue(path, title, author, variant, &key, false);
        return true;
    }
    if (!allow_decode) { if (pending) *pending = true; return false; }

    bool good=false,cache_result=true,identity=false,png=false;
    uint8_t *data=NULL,id[32];size_t size=0;char persistent[120];
    esp_err_t source_error=ESP_ERR_NOT_FOUND;
    {
        SHELF_PERF_SCOPE(perf,SP_COVER_SOURCE,epub,0);
        if(epub)source_error=book_epub_cover(path,&data,&size,&png);
        // Verify actual cover bytes even when source size and mtime were preserved.
        // No full-book digest and no hashing on scan/allow_decode=false paths.
        if((source_error==ESP_OK&&data&&size)||(!epub||source_error==ESP_ERR_NOT_FOUND))
            identity=cover_persist_identity(path,title,author,data,size,png,variant,id)&&cover_persist_path(&key,persistent);
        perf.b=identity;
    }
    if(!cover_source_unchanged(path,&key)){free(data);return false;}
    bool needs_stamp=false;
    if(identity&&cover_persist_read(persistent,path,id,variant,out,width,height,&key,&needs_stamp)){
        good=cover_source_unchanged(path,&key);
        if (good) {
            if (needs_stamp) (void)cover_persist_write(persistent,path,id,variant,*width,*height,out,&key);
            cover_verified_note(data ? &artwork_key : &key, id);
            if (!warm) cover_warm_enqueue(path, title, author, variant, &key, false);
        }
        free(data);return good;
    }
    {
        SHELF_PERF_SCOPE(perf,SP_COVER_DECODE,epub,0);
        if(epub&&source_error==ESP_OK){
            unsigned source_w=0,source_h=0;
            if(book_image_dimensions(data,size,png,&source_w,&source_h)){
                book_cover_fit_size(source_w,source_h,key.width,key.height,width,height);
                good=book_cover_image_grayscale(data,size,png,*width,*height,out);
            }
            // Do not persist a temporary image-decoder fallback as a real-cover result.
            if(!good)identity=false;
        }
        if(source_error==ESP_ERR_NO_MEM)cache_result=false;
        if(!good){
            book_cover_fit_size(BOOK_COVER_W,BOOK_COVER_H,key.width,key.height,width,height);
            good=book_auto_cover_render(path,title,author,*width,*height,out);
        }
        perf.b=good;
    }
    const bool real_artwork = data && identity;
    free(data);
    if(!cover_source_unchanged(path,&key))return false;
    if(good&&cache_result){
        // 一份经校验的派生图可同时服务当前和后续会话。/ One verified thumbnail serves this session and subsequent ones.
        if (identity && cover_persist_write(persistent,path,id,variant,*width,*height,out,&key)) {
            cover_verified_note(real_artwork ? &artwork_key : &key, id);
        } else {
            key.width=*width;key.height=*height;
            cover_cache_write(cache_path,&key,out);
        }
    }
    if (good && !warm) cover_warm_enqueue(path, title, author, variant, &key, true);
    return good;
}

bool book_cover_load_fitted_gray(const char *path, const char *title, const char *author,
                                book_cover_size_t variant, uint8_t *out, bool allow_decode, bool *pending,
                                unsigned *width, unsigned *height) {
    return load_fitted_gray(path, title, author, variant, out, allow_decode, false, pending, width, height);
}

static bool cover_warm_present(const cover_warm_job_t *job, book_cover_size_t size) {
    // 已有档位仍在真正显示时核对内容；预生成只补缺失格，避免每次开机重新读整本封面。
    // Validate existing tiers on display; prewarming fills missing tiers without revisiting cover data each boot.
    cover_cache_header_t key = job->key;
    unsigned width, height;
    book_cover_bounds(size, &width, &height);
    key.width = width;
    key.height = height;
    struct stat st;
    char path[120];
    return cover_persist_path(&key, path) && !stat(path, &st) && S_ISREG(st.st_mode) &&
           st.st_size > (off_t)sizeof(cover_persist_header_t) &&
           st.st_size <= (off_t)(sizeof(cover_persist_header_t) + book_cover_capacity(size) + sizeof(cover_persist_stamp_t));
}

void book_cover_warm_tick(int64_t now_ms, bool idle) {
    if (!s_cover_job_count) return;
    cover_warm_reset_on_epoch();
    if (!s_cover_job_count) return;
    if (!idle || !s_cover_warm_due) {
        s_cover_warm_due = now_ms + COVER_WARM_DELAY_MS;
        return;
    }
    if (now_ms < s_cover_warm_due) return;
    s_cover_warm_due = now_ms + COVER_WARM_DELAY_MS;

    cover_warm_job_t *job = &s_cover_jobs[0];
    if (job->missing && cover_source_unchanged(job->path, &job->key)) {
        const book_cover_size_t size = job->missing & (1u << BOOK_COVER_INTRO)
            ? BOOK_COVER_INTRO : (book_cover_size_t)__builtin_ctz(job->missing);
        if (job->verify_existing || !cover_warm_present(job, size)) {
            uint8_t *pixels = heap_caps_malloc(book_cover_capacity(size), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
            unsigned width, height;
            bool ok = pixels && load_fitted_gray(job->path, job->title, job->author, size, pixels,
                                                 true, true, NULL, &width, &height);
            free(pixels);
            job->failed |= !ok;
        }
        job->missing &= ~(1u << size);
        if (job->missing) return;
        if (!job->failed) {
            s_cover_recent[s_cover_recent_next] = job->identity;
            s_cover_recent_next = (s_cover_recent_next + 1) % COVER_WARM_RECENT;
        }
    }
    --s_cover_job_count;
    if (s_cover_job_count) {
        memmove(s_cover_jobs, s_cover_jobs + 1, s_cover_job_count * sizeof(*s_cover_jobs));
    } else {
        free(s_cover_jobs);
        s_cover_jobs = NULL;
    }
}
