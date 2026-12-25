#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exercise production Banner reuse and invalidation with fault-injected render/filesystem dependencies."""
from pathlib import Path
import subprocess,tempfile
R=Path(__file__).resolve().parents[1]
src=(R/'main/apps/app_dashboard.c').read_text()
block=src[src.index('typedef struct {\n    content_banner_config_t config;'):src.index('\nstatic void draw_home_banner')]
unit=r'''
#define _DEFAULT_SOURCE
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "content_library.h"
#include "shelf_perf.h"
#define TTF_FONT_PATH_MAX 288
#define UI_STATUS_HEIGHT 56
#define UI_HOME_MODULE_HEIGHT 320
#define HOME_RECORD_TOP (UI_STATUS_HEIGHT+UI_HOME_MODULE_HEIGHT)
#define ui_snprintf snprintf
#define ESP_OK 0
typedef struct{int week_y,grid_y;}home_geometry_t;
static home_geometry_t home_geometry(void){return (home_geometry_t){0};}
static uint32_t epoch=8;
static bool builtin=true;
static int weight=3,language,renders,failures;
static char active[288]="builtin";
static content_banner_config_t config;
static bool missing;
static unsigned file_version;
static unsigned char frame_value=23;
static uint32_t book_index_cache_epoch(void){return epoch;}
static int ttf_get_weight(void){return weight;}
static bool ttf_font_is_builtin(void){return builtin;}
static const char *ttf_font_path(void){return active;}
static int app_settings_language(void){return language;}
static home_widget_t type[2]={HOME_WIDGET_BANNER,HOME_WIDGET_READING};
home_widget_t content_home_widget(unsigned slot){return type[slot];}
uint8_t content_home_widget_target(unsigned slot){return slot?80:90;}
bool content_home_calendar_sunday(unsigned slot){return slot!=0;}
bool content_home_calendar_show_lunar(unsigned slot){return slot==0;}
void content_widget_banner_load(unsigned slot,content_banner_config_t *out){*out=config;if(slot)strcpy(out->text,"slot B");}
static int fake_stat(const char *p,struct stat *st){assert(*p);if(missing)return -1;memset(st,0,sizeof(*st));st->st_mode=S_IFREG;st->st_size=111+file_version;st->st_mtime=222+file_version;return 0;}
#define stat(p,s) fake_stat(p,s)
static bool ui_banner_preview_config(const content_banner_config_t *cfg,uint32_t day,bool valid,uint8_t **out,bool *fits){
 (void)cfg;(void)day;(void)valid;++renders;*out=NULL;*fits=true;
 if(failures){--failures;return false;}
 *out=malloc(684*320/2);assert(*out);memset(*out,frame_value,684*320/2);return true;
}
'''+block+r'''
static void rebuild(void){int before=renders;prepare_quote_bitmap();assert(renders==before+1&&s_home_banners[0].valid);}
static void reuse(void){int before=renders;uint8_t *p=s_home_banners[0].bitmap;prepare_quote_bitmap();assert(renders==before&&p==s_home_banners[0].bitmap&&s_home_banners[0].valid);for(unsigned i=0;i<684*320/2;++i)assert(p[i]==frame_value);}
int main(void){
 memset(&config,0,sizeof(config));config.version=3;config.show_date=config.show_text=1;config.quote_px=96;strcpy(config.text,"quote");
 load_home_widgets();rebuild();reuse();
 ++language;rebuild();++weight;rebuild();
 strcpy(active,"/sdcard/fonts/system.ttf");builtin=false;rebuild();reuse();
 const unsigned char *bytes=(const unsigned char*)&config;
 (void)bytes;
 config.date_y=70;load_home_widgets();rebuild();config.text_y=120;load_home_widgets();rebuild();config.align=1;load_home_widgets();rebuild();
 config.quote_px=108;load_home_widgets();rebuild();strcpy(config.text,"new text\nline two");load_home_widgets();rebuild();
 config.show_date=0;load_home_widgets();rebuild();config.show_text=0;load_home_widgets();rebuild();
 config.mode=1;strcpy(config.image,"/sdcard/banner pic/test.png");load_home_widgets();rebuild();reuse();
 ++file_version;rebuild();reuse();
 ++epoch;rebuild();reuse(); /* Same size/mtime changes retired by media/commit epoch. */
 config.show_text=1;strcpy(config.font,"/sdcard/fonts/quote.ttf");load_home_widgets();rebuild();reuse();
 missing=true;int n=renders;prepare_quote_bitmap();assert(renders==n+1&&!s_home_banners[0].valid);prepare_quote_bitmap();assert(renders==n+2&&!s_home_banners[0].valid);
 missing=false;rebuild();reuse();
 ++epoch;failures=1;n=renders;prepare_quote_bitmap();assert(renders==n+2&&s_home_banners[0].bitmap&&!s_home_banners[0].valid);rebuild();reuse();
 ++epoch;failures=2;n=renders;prepare_quote_bitmap();assert(renders==n+2&&!s_home_banners[0].bitmap&&!s_home_banners[0].valid);rebuild();reuse();
 clear_quote_bitmap();assert(!s_home_banners[0].bitmap&&!s_home_banners[0].valid);rebuild();reuse();
 type[1]=HOME_WIDGET_BANNER;load_home_widgets();
 int before=renders;prepare_quote_bitmap();
 assert(renders==before+1&&s_home_banners[0].bitmap!=s_home_banners[1].bitmap);
 assert(!strcmp(s_home_banners[1].key.config.text,"slot B"));
 type[0]=HOME_WIDGET_CALENDAR;load_home_widgets();
 assert(!s_home_banners[0].bitmap&&s_home_banners[1].valid);
 clear_quote_bitmap();puts("PASS production Banner cache: independent slots, reuse, invalidation and render fallbacks");
}
'''
# Media callback must discard the image before rebuilding even if metadata matches.
assert 'clear_quote_bitmap();' in src.split('static void on_media_ready',1)[1].split('static app_redraw_t on_tick',1)[0]
assert 'clear_quote_bitmap();' in src.split('static void on_media_lost',1)[1].split('}',1)[0]
with tempfile.TemporaryDirectory(prefix='home-banner-',dir=R/'build') as tmp:
 p=Path(tmp);(p/'test.c').write_text(unit)
 subprocess.run(['cc','-std=gnu11','-Wall','-Wextra','-Wno-unused-function','-Werror','-fsanitize=address,undefined','-I'+str(R/'main/book'),'-I'+str(R/'main'),'-I'+str(R/'tools/html_text_stubs'),str(p/'test.c'),'-o',str(p/'test')],check=True)
 subprocess.run([str(p/'test')],check=True)
