#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exercise the actual shelf fast path and its fallbacks against a local fixture."""
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
SOURCE = (ROOT / "main/apps/app_book.c").read_text()

def extract(name):
    match = re.search(r"^(?:static )?[^;\n]+\b" + name + r"\([^;\n]*\) \{", SOURCE, re.M)
    assert match, name
    at, depth = match.end(), 1
    while depth:
        depth += (SOURCE[at] == "{") - (SOURCE[at] == "}")
        at += 1
    return SOURCE[match.start():at]

unit = r'''
#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <utime.h>
#define BOOK_STORE_PATH_MAX 288
#define SHELF_HIDDEN_NS "hidden"
#define ESP_OK 0
#define ESP_ERR_NVS_NOT_FOUND 1
#define ESP_ERR_NOT_FINISHED 2
#define ESP_ERR_NO_MEM 3
#define ESP_FAIL -1
#define MALLOC_CAP_SPIRAM 1
#define MALLOC_CAP_8BIT 2
#define UI_MSG(s) (s)
typedef int esp_err_t;
typedef int records_handle_t;
enum {NVS_READONLY=0};
typedef struct {int leaf;} app_ctx_t;
typedef struct {uint8_t pct;uint16_t chapter;uint32_t last_open_s,file_size;} book_progress_t;
typedef struct {char path[288];uint32_t size;time_t modified;bool removed,has_progress;
                unsigned pct,chapter,recent;} shelf_entry_t;
typedef struct pending_progress {char path[288];book_progress_t value,saved;
                bool dirty,progress_saved,latest,source_replaced,known_replacement,saved_known;
                uint64_t card_id,content_sample; uint32_t media_epoch,source_size;
                time_t modified; bool *watch; struct pending_progress *next;} pending_progress_t;
typedef struct {bool mounted;uint64_t card_id;} read_pico_sd_info_t;
typedef struct {records_handle_t hidden;bool truncated;} shelf_backfill_t;
static shelf_entry_t s_shelf[3];
static int s_count, scans, reads, sorts, locks;
static bool fail_save, s_shelf_progress_valid=true;
static bool s_save_failed, fail_stat, fail_sample, fail_archive;
static pending_progress_t *s_pending, *s_active_progress;
static const char *s_text;
static unsigned s_unsaved, autosaves, archive_calls, archive_notices, sample_reads, retired;
static uint32_t archive_size=3;
static bool s_shelf_index_dirty;
static unsigned revision,s_shelf_progress_revision;
static char s_shelf_progress_path[288];
static uint64_t mounted_card=11;
static uint32_t epoch = 1;
static int read_pico_sd_get_info(read_pico_sd_info_t *card){
    *card=(read_pico_sd_info_t){.mounted=!!mounted_card,.card_id=mounted_card};
    return ESP_OK;
}
static uint32_t record_store_media_epoch(void){return epoch;}
static bool book_progress_watch_invalidated(const bool *watch){return watch && *watch;}
static void book_progress_watch_rebind(bool *watch){(void)watch;}
static bool *book_progress_watch_create(const char *path){assert(path);return calloc(1,sizeof(bool));}
static void book_progress_watch_destroy(bool *watch){free(watch);}
static const char *fixture_path(const char *path){
    if(!strncmp(path,"/flash/books/",13))return path+13;
    return !strncmp(path,"/sdcard/",8) ? path+8 : path;
}
static int fixture_stat(const char *path,struct stat *st){
    if(fail_stat){errno=EIO;return -1;}
    return stat(fixture_path(path),st);
}
static FILE *fixture_fopen(const char *path,const char *mode){
    if(!strcmp(mode,"rb")){++sample_reads;if(fail_sample)return NULL;}
    return fopen(fixture_path(path),mode);
}
static unsigned progress_kv_revision(void){return revision;}
static void copy_text(char *out,size_t cap,const char *path){snprintf(out,cap,"%s",path);}
static void record_store_lock(void){++locks;}
static void record_store_unlock(void){assert(locks==1);--locks;}
static void *heap_caps_malloc(size_t size,int caps){(void)caps;return malloc(size);}
static int64_t esp_timer_get_time(void){return 1000000;}
static void ui_nav_notice_show(const char *text,int64_t ms){
    assert(ms==1000&&!strcmp(text,"阅读进度已另存"));++archive_notices;
}
static esp_err_t book_progress_archive_conflict(const char *path,const book_progress_t *p,
                                                uint64_t sample,int64_t modified){
    assert(locks==1&&mounted_card==11&&(!strcmp(path,"/sdcard/A.epub")||!strcmp(path,"/flash/books/B.txt")));
    (void)sample;
    assert(p->pct==42&&p->file_size==archive_size&&modified>0);
    ++archive_calls;return fail_archive?ESP_FAIL:ESP_OK;
}
static esp_err_t book_progress_retire_conflict(const char *path,const book_progress_t *p,
                                               uint64_t sample,int64_t modified){
    assert(locks==1&&mounted_card==11&&path&&p->last_open_s==123&&sample&&modified>0);
    ++retired;return ESP_OK;
}
static bool book_progress_same_position(const book_progress_t *a,const book_progress_t *b){
    return a->last_open_s==b->last_open_s&&a->chapter==b->chapter&&a->pct==b->pct&&a->file_size==b->file_size;
}
static unsigned snapshot_notes;
static int book_progress_save_with_sequence(const char *path,const book_progress_t *p,uint32_t *seq){
    assert(locks==1&&path&&p);revision+=2;if(!fail_save)*seq=123;return fail_save?-1:0;
}
static void book_recent_index_note(const char *path,const book_progress_t *p,unsigned before,unsigned after) {
    (void)path;(void)p;(void)before;(void)after;
}
static void book_progress_snapshot_note(const char *path,const book_progress_t *p,unsigned before,unsigned after){
    assert(locks==1&&path&&p->last_open_s==123&&after==revision&&before<after);++snapshot_notes;
}
static int book_progress_set_last_path(const char *path){assert(locks==1&&path);++revision;return 0;}
static bool book_progress_load(const char *path,uint32_t size,book_progress_t *p){
    assert(path&&size==3);++reads;*p=(book_progress_t){.pct=65,.chapter=2,.last_open_s=123,.file_size=size};return true;
}
static void scan_shelf(app_ctx_t *c){
    (void)c;++scans;s_shelf_progress_revision=revision;s_shelf_progress_valid=true;s_shelf_progress_path[0]=0;
}
static void sort_shelf(app_ctx_t *c){c->leaf=0;++sorts;}
static bool update_cached_document_progress(const char *path,uint32_t size){(void)path;(void)size;return false;}
static void sort_documents(void){assert(false);}
static bool flush_reading_stats(void){return true;}
static void save_progress(void);
static int records_open(const char *ns,int mode,records_handle_t *h){(void)ns;(void)mode;*h=1;return 0;}
static void records_close(records_handle_t h){assert(h==1);}
static bool shelf_backfill_visit(const char *path,const book_progress_t *p,void *context){
    assert(((shelf_backfill_t*)context)->hidden==1);
    copy_text(s_shelf[s_count].path,sizeof(s_shelf[s_count].path),path);
    s_shelf[s_count++].pct=p->pct;return true;
}
#define stat(path, st) fixture_stat(path, st)
#define fopen(path, mode) fixture_fopen(path, mode)
'''
unit += re.search(r"typedef enum \{ PROGRESS_SOURCE_[^}]*\} progress_source_status_t;",SOURCE).group()
unit += "\n".join(extract(name) for name in ("progress_card_id", "progress_content_sample",
                                              "pending_source_status", "pending_find", "pending_remove",
                                              "pending_reserve", "pending_resume_saved", "pending_flush", "retry_progress",
                                              "app_book_flush_pending",
                                              "apply_cached_progress", "refresh_cached_progress"))
unit += r'''
static void save_progress(void){
    assert(s_text&&s_active_progress);
    ++autosaves;s_active_progress->dirty=true;
    if(pending_flush(s_active_progress))s_unsaved=0;
}
int main(void){
    FILE *f=fopen("A.epub","wb");assert(f&&fputs("abc",f)>=0&&!fclose(f));
    f=fopen("B.txt","wb");assert(f&&fputs("abc",f)>=0&&!fclose(f));
    s_count=1;strcpy(s_shelf[0].path,"A.epub");s_shelf[0].size=3;
    struct stat st;assert(!stat("A.epub",&st));s_shelf[0].modified=st.st_mtime;
    pending_progress_t a={.path="A.epub",.card_id=11,.media_epoch=1,.dirty=true,.latest=true};
    pending_progress_t b={.path="B.txt",.card_id=11,.media_epoch=1,.dirty=true,.latest=true};
    app_ctx_t c={0};
    refresh_cached_progress(&c);assert(!reads&&!scans&&!sorts);
    assert(pending_flush(&a)&&!a.dirty);
    a.dirty=true;a.progress_saved=false;assert(pending_flush(&a));
    refresh_cached_progress(&c);assert(reads==1&&!scans&&sorts==1&&s_shelf[0].pct==65&&s_shelf[0].recent==123);
    refresh_cached_progress(&c);assert(reads==1&&!scans);
    assert(pending_flush(&b));
    refresh_cached_progress(&c);assert(reads==2&&!scans&&s_count==2&&s_shelf[1].pct==65);
    ++revision;refresh_cached_progress(&c);assert(scans==1&&reads==2);
    fail_save=true;a.dirty=true;a.progress_saved=false;assert(!pending_flush(&a)&&a.dirty);
    assert(!locks&&!s_shelf_progress_valid&&snapshot_notes==3);
    refresh_cached_progress(&c);assert(scans==2&&reads==2);
    fail_save=false;a.dirty=true;b.dirty=true;b.progress_saved=false;
    assert(pending_flush(&a)&&pending_flush(&b)&&!s_shelf_progress_valid);
    refresh_cached_progress(&c);assert(scans==3&&reads==2);
    const char *path="/sdcard/A.epub";
    pending_progress_t *removed=NULL,*replacement=NULL;
    assert(pending_reserve(path,&st,&removed)==ESP_OK&&removed->content_sample);
    removed->value=(book_progress_t){.pct=42,.file_size=3};
    removed->dirty=removed->latest=s_save_failed=true;
    unsigned unchanged=revision;
    mounted_card=0;++epoch;
    assert(app_book_flush_pending()==ESP_FAIL&&removed->dirty&&revision==unchanged);
    mounted_card=22;++epoch;
    assert(app_book_flush_pending()==ESP_FAIL&&removed->dirty&&revision==unchanged);
    assert(pending_reserve(path,&st,&replacement)==ESP_OK&&replacement!=removed);
    pending_remove(replacement);
    mounted_card=11;++epoch;
    fail_sample=true;
    assert(app_book_flush_pending()==ESP_FAIL&&removed->dirty&&!removed->source_replaced);
    assert(pending_reserve(path,&st,&replacement)==ESP_ERR_NOT_FINISHED&&!replacement);
    fail_sample=false;
    assert(app_book_flush_pending()==ESP_OK&&!s_pending&&revision==unchanged+3&&!archive_calls);

    assert(pending_reserve(path,&st,&removed)==ESP_OK);
    removed->value=(book_progress_t){.pct=42,.file_size=3};
    removed->dirty=removed->latest=s_save_failed=true;
    unchanged=revision;
    ++epoch;
    f=fopen("A.epub","wb");assert(f&&fputs("xyz",f)>=0&&!fclose(f));
    const struct utimbuf original_time={.actime=st.st_atime,.modtime=st.st_mtime};
    assert(!utime("A.epub",&original_time));
    assert(!stat(path,&st));
    assert(pending_reserve(path,&st,&replacement)==ESP_OK&&removed!=replacement&&removed->source_replaced);
    removed->saved=(book_progress_t){.pct=65,.chapter=2,.last_open_s=123,.file_size=3};
    removed->saved_known=true;
    book_progress_t restored;
    assert(!pending_resume_saved(replacement,3,&restored));
    fail_archive=true;
    s_active_progress=replacement;s_text="current";s_unsaved=8;
    replacement->value=(book_progress_t){.pct=7,.file_size=3};
    assert(app_book_flush_pending()==ESP_FAIL&&removed->dirty&&revision==unchanged+2);
    assert(autosaves==1&&archive_calls==1&&!archive_notices&&!s_unsaved&&!retired);
    fail_archive=false;
    assert(app_book_flush_pending()==ESP_OK&&s_pending==replacement);
    assert(autosaves==1&&archive_calls==2&&archive_notices==1&&revision==unchanged+2&&retired==1);
    assert(app_book_flush_pending()==ESP_OK&&archive_calls==2);
    pending_remove(replacement);
    s_text=NULL;
    for(int mode=0;mode<4;++mode) {
        archive_size=mode==3 ? 65537 : 4096;
        unsigned sampled=sample_reads;
        char data[4096];memset(data,'a',sizeof(data));
        f=fopen(path,"wb");assert(f);
        for (uint32_t bytes=archive_size;bytes;) {
            size_t chunk=bytes<sizeof(data)?bytes:sizeof(data);
            assert(fwrite(data,1,chunk,f)==chunk);bytes-=(uint32_t)chunk;
        }
        assert(!fclose(f)&&!stat(path,&st));
        fail_sample=mode==1;
        assert(pending_reserve(path,&st,&removed)==ESP_OK);
        fail_sample=false;
        if(mode==3)assert(sample_reads==sampled);
        removed->value=(book_progress_t){.pct=42,.file_size=archive_size};
        removed->dirty=removed->latest=s_save_failed=true;
        ++epoch;
        unsigned before_archive=archive_calls;
        unchanged=revision;
        if(mode==0) {
            f=fopen(path,"r+b");assert(f&&!fseek(f,1024,SEEK_SET)&&fputc('b',f)=='b'&&!fclose(f));
            const struct utimbuf times={.actime=st.st_atime,.modtime=st.st_mtime};
            assert(!utime(fixture_path(path),&times));
        } else if(mode==2) assert(!remove(fixture_path(path)));
        fail_stat=true;
        assert(app_book_flush_pending()==ESP_FAIL&&archive_calls==before_archive&&s_pending==removed);
        fail_stat=false;
        assert(app_book_flush_pending()==ESP_OK&&archive_calls==before_archive+1);
        assert(revision==unchanged&&!s_pending);
    }
    mounted_card=0;
    const char *internal="/flash/books/B.txt";
    assert(!stat(internal,&st)&&pending_reserve(internal,&st,&removed)==ESP_OK);
    assert(removed->card_id==UINT64_MAX);
    archive_size=3;
    removed->value=(book_progress_t){.pct=42,.file_size=3};
    removed->dirty=s_save_failed=true;
    unsigned before_archive=archive_calls;
    assert(app_book_flush_pending()==ESP_FAIL&&archive_calls==before_archive);
    mounted_card=11;++epoch;
    assert(app_book_flush_pending()==ESP_OK&&archive_calls==before_archive+1&&!s_pending);
    assert(revision==unchanged);
    puts("PASS pending progress across TF swaps, transient read, same-size replacement, archive retry, and independent reader autosave");
    puts("PASS unchanged shelf, one saved book, out-of-root entry, external revisions, failed save and multiple paths");
}
'''
with tempfile.TemporaryDirectory(dir=ROOT / "build", prefix="shelf-progress-") as tmp:
    path = Path(tmp)
    (path / "test.c").write_text(unit)
    subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined",
                    str(path / "test.c"), "-o", str(path / "test")], check=True)
    subprocess.run([str(path / "test")], cwd=path, check=True)
