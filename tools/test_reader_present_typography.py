#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Reproduce global app_present -> reader custom present -> idle/prefetch header state leak."""
from pathlib import Path
import subprocess,tempfile,sys
R=Path(__file__).resolve().parents[1]
base=(R/'tools/test_navigation_perf.py').read_text().split('# Home-only harness',1)[0]
ns={'__file__':str(R/'tools/test_navigation_perf.py')};exec(base,ns)
function=ns['function'];unit=ns['unit'];book=(Path(sys.argv[1]) if len(sys.argv)>1 else R/'main/apps/app_book.c').read_text()
nav=(R/'main/ui/ui_nav.c').read_text()
controls=(R/'main/apps/reader_controls_ui.h').read_text()
unit=unit.replace("static void ui_text_set_system_scale(bool b){assert(b);step('S',0);}","static bool s_system_text_scale;static void ui_text_set_system_scale(bool b){s_system_text_scale=b;}")
unit=unit.replace('static bool active=true,s_home_force_full_once,s_history_open;', 'static bool active=true;').replace('static EpdRect s_area;', '')
unit=unit.replace("static bool app_font_activate_system(void){step('F',11);return true;}", "")
unit+=r'''
#include "book/content_language.h"
#undef UI_MSG
#include "ui/ui_i18n.h"
#define UI_PAGE_Y(y) ((y)-24)
#define UI_LOCK_HEIGHT 1216
#define UI_GRAY_SECTION_LINE 0x58
#define UI_SUBPAGE_RULE_Y UI_PAGE_Y(151)
#define UI_SECTION_LINE_HEIGHT 2
#define UI_INK_BLACK 0
#define UI_INK_WHITE 15
#define EPD_DRAW_ALIGN_CENTER 0
static int s_view;enum{SHELF,READING};
static int header_px,physical_header,prepared_header;
static bool fullscreen,cleanup,prepare,landscape;
static bool reader_landscape(void){return landscape;}
static bool s_reader_cleanup,s_reader_fullscreen,s_reader_immersive;
static bool area_changed;
static unsigned status_writes;
enum EpdRotation { PORTRAIT, LANDSCAPE };
static enum EpdRotation rotation=PORTRAIT;
static enum EpdRotation epd_get_rotation(void){return rotation;}
static void epd_set_rotation(enum EpdRotation value){rotation=value;}
static void reader_set_landscape_rotation(void){rotation=LANDSCAPE;}
static bool app_book_reader_body_visible(void){return s_view==READING;}
static EpdRect ui_rotate_rect_to_fb(EpdRect area){
    assert(area.x==0&&area.y==0&&area.height==UI_STATUS_HEIGHT);
    if(rotation==PORTRAIT)return (EpdRect){0,0,area.height,area.width};
    return area;
}
static bool display_area_changed(void *hl,EpdRect area){
    (void)hl;
    assert(area.width==(rotation==PORTRAIT?UI_STATUS_HEIGHT:UI_LOCK_HEIGHT));
    assert(area.height==(rotation==PORTRAIT?UI_LOCK_WIDTH:UI_STATUS_HEIGHT));
    return area_changed;
}
static enum EpdDrawError update_display_reader_status(void *hl,EpdRect strip){
    (void)hl;
    assert(strip.x==0&&strip.y==0&&strip.height==UI_STATUS_HEIGHT);
    assert(strip.width==(rotation==PORTRAIT?UI_LOCK_WIDTH:UI_LOCK_HEIGHT));
    ++status_writes;
    area_changed=false;
    return EPD_DRAW_SUCCESS;
}
static char s_book_title[128]="A readable title",s_title[128]="Chapter";
static char s_path[80], drawn_title[144];
static bool book_excerpt_path(const char *path){return !strncmp(path,"/sdcard/excerpts/",17);}
static void reader_status(uint8_t *fb,const char *title,bool wide){
    (void)fb;assert(!wide);snprintf(drawn_title,sizeof(drawn_title),"%s",title);
}
static const char *s_font_path="/sdcard/fonts/Reader.ttf";
static bool s_reader_english,use_reader_face=true,header_uses_reader_face;
static content_language_t s_reader_language;
static bool ttf_font_has_text(const char *text){return (unsigned char)text[0]<128;}
static bool app_font_activate_system(void){assert(use_reader_face);use_reader_face=false;return true;}
static void app_font_restore_reading(const char *path){assert(path==s_font_path&&!use_reader_face);use_reader_face=true;}
static void copy_text(char *out,size_t cap,const char *text){snprintf(out,cap,"%s",text);}
static void ui_nav_close_in(uint8_t *f,EpdRect r){(void)f;assert(r.x==(landscape?12:24)&&r.width==(landscape?60:68)&&r.y+r.height/2==(landscape?36:90));}
static void epd_fill_rect(EpdRect r,int gray,uint8_t *f){(void)f;assert(!landscape&&r.x==0&&r.y==127&&r.width==684&&r.height==2&&gray==UI_GRAY_SECTION_LINE);}
static void ui_hairline(uint8_t *f,int y,int x,int w,int gray){(void)f;assert(landscape&&y==69&&x==0&&w==1216&&gray==UI_GRAY_SECTION_LINE);}
static int ttf_text_width_px(int px,const char *text){return px*(int)strlen(text)/2;}
static void ttf_measure_line_px(int px,const char *s,int *above,int *below){assert(px==32&&ttf_text_width_px(px,s)<=450);*above=22;*below=6;}
static void ttf_draw_text_px(uint8_t *f,int x,int y,int px,const char *s,int align,int fg,int bg){(void)f;snprintf(drawn_title,sizeof(drawn_title),"%s",s);assert(x==(landscape?608:342)&&y==(landscape?44:98)&&align==EPD_DRAW_ALIGN_CENTER&&fg==0&&bg==15);header_px=px;header_uses_reader_face=use_reader_face;}
'''
unit+=function(nav,'EpdRect ui_nav_subpage_close_rect(void) {')
unit+=function(nav,'void ui_nav_subpage_frame(uint8_t *fb) {')
unit+=function(book,'static void fit_ttf_text(char* text, int px, int width) {')
unit+=function(book,'static EpdRect reader_portrait_close_rect(void) {')
unit+=function(book,'static EpdRect reader_close_rect(void) {')
unit+=function(book,'static void reader_header_title(char *title, size_t capacity) {')
unit+=function(book,'static void draw_reader_header(uint8_t *fb) {')
unit+=function(book,'static enum EpdDrawError present_reader_status(')
unit+=function(controls,'static void reader_page_status(uint8_t *fb) {')
prefix=book.split('static bool present(app_ctx_t* ctx, app_redraw_t redraw) {',1)[1].split('    if (s_presented_view',1)[0]
unit+='static bool book_present(app_ctx_t *ctx,app_redraw_t redraw){(void)ctx;'+prefix+r'''
 if(prepare&&!fullscreen){draw_reader_header(ctx->fb);prepared_header=header_px;}
 if(cleanup&&!fullscreen)physical_header=prepared_header;
 return true;
}
'''
unit+=function((R/'main/app/app_loop.c').read_text(),'void app_present(app_ctx_t* ctx, const app_desc_t* app, app_redraw_t redraw) {')
unit+=r'''
int main(void){
 app_ctx_t ctx={0};app_desc_t book={.id=1,.present=book_present};
 s_view=READING;physical_header=prepared_header=32;prepare=true;cleanup=true;
 ui_text_set_system_scale(false);app_present(&ctx,&book,APP_REDRAW_AREA);
 fprintf(stderr,"Periodic cleanup header: expected=32 actual=%d prepared=%d\n",physical_header,prepared_header);
 assert(physical_header==32);
 for(int full=0;full<2;++full){
  s_view=READING;fullscreen=full;prepare=false;cleanup=false;
  ui_text_set_system_scale(false);draw_reader_header(ctx.fb);physical_header=prepared_header=header_px;assert(header_px==32);
  for(int turn=1;turn<=12;++turn){
   // Idle calls precede background preparation and must preserve reading scale too.
   app_present(&ctx,&book,APP_REDRAW_NONE);assert(!s_system_text_scale);
   app_present(&ctx,&book,APP_REDRAW_DONE);assert(!s_system_text_scale);
   draw_reader_header(ctx.fb);prepared_header=header_px;assert(prepared_header==32);
   cleanup=turn%3==0;prepare=true;app_present(&ctx,&book,APP_REDRAW_AREA);
   assert(header_px==32&&physical_header==32&&!s_system_text_scale);
  }
 }
 landscape=true;draw_reader_header(ctx.fb);assert(header_px==32);
 s_reader_english=true;
 draw_reader_header(ctx.fb);assert(header_uses_reader_face);
 strcpy(s_book_title,"中文书名");
 draw_reader_header(ctx.fb);assert(!header_uses_reader_face&&use_reader_face&&header_px==32);
 s_reader_english=false;s_reader_language=CONTENT_LANGUAGE_VIETNAMESE;
 draw_reader_header(ctx.fb);assert(!header_uses_reader_face&&use_reader_face&&header_px==32);
 landscape=false;
 strcpy(s_path,"/sdcard/excerpts/Sample.md");
 draw_reader_header(ctx.fb);assert(!strcmp(drawn_title,"摘录·中文书名"));
 reader_page_status(ctx.fb);assert(!strcmp(drawn_title,"摘录·中文书名"));
 ui_i18n_set_english(true);
 strcpy(s_book_title,"A book");
 draw_reader_header(ctx.fb);assert(!strcmp(drawn_title,"Excerpts · A book"));
 reader_page_status(ctx.fb);assert(!strcmp(drawn_title,"Excerpts · A book"));
 for(int wide=0;wide<2;++wide){
   app_redraw_t redraw=wide?APP_REDRAW_PAGE:APP_REDRAW_AREA;
   unsigned writes=status_writes;
   area_changed=true;
   assert(present_reader_status(&ctx,redraw,wide)==EPD_DRAW_SUCCESS);
   assert(status_writes==writes+1&&rotation==PORTRAIT);
   assert(present_reader_status(&ctx,redraw,wide)==EPD_DRAW_SUCCESS);
   assert(status_writes==writes+1);
   area_changed=true;s_reader_fullscreen=true;s_reader_immersive=true;
   assert(present_reader_status(&ctx,redraw,wide)==EPD_DRAW_SUCCESS);
   s_reader_immersive=false;s_reader_cleanup=true;
   assert(present_reader_status(&ctx,redraw,wide)==EPD_DRAW_SUCCESS);
   s_reader_cleanup=false;
   assert(present_reader_status(&ctx,APP_REDRAW_FULL,wide)==EPD_DRAW_SUCCESS);
   assert(status_writes==writes+1&&rotation==PORTRAIT);
   assert(present_reader_status(&ctx,redraw,wide)==EPD_DRAW_SUCCESS);
   assert(status_writes==writes+2&&rotation==PORTRAIT);
   s_reader_fullscreen=false;
 }
 s_view=SHELF;app_present(&ctx,&book,APP_REDRAW_NONE);assert(s_system_text_scale);
 puts("PASS reader typography and changed-only status strips in portrait and landscape");
}
'''
with tempfile.TemporaryDirectory(prefix='reader-type-',dir=R/'build') as tmp:
 p=Path(tmp);(p/'test.c').write_text(unit)
 subprocess.run(['cc','-std=gnu11','-DSHELF_PERF_HOST_TEST','-Wall','-Wextra','-Werror','-Wno-unused-function','-fsanitize=address,undefined','-I'+str(R/'main'),str(p/'test.c'),str(R/'main/ui/ui_i18n.c'),'-o',str(p/'test')],check=True)
 subprocess.run([str(p/'test')],check=True)
