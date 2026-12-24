/* SPDX-License-Identifier: Apache-2.0
 * 中文：Banner草稿控件与TF图片浏览器；只有保存写入配置。
 * English: Draft banner controls and TF image browsing; only Save persists configuration.
 */
#include "file_thumbnail.h"
#include "file_thumbnail_ui.h"

#ifndef PICO_HOST_SIMULATOR
// TF卡FatFS不支持符号链接；宿主检查仍拒绝符号链接。/ FatFS has no symlinks; host checks still reject links.
#define banner_image_stat stat
#else
#define banner_image_stat lstat
#endif
enum { BANNER_PICK_TOP = 366, BANNER_PICK_COLUMNS = 2, BANNER_PICK_ROWS = 3,
       BANNER_PICK_ITEMS = BANNER_PICK_COLUMNS * BANNER_PICK_ROWS };
typedef struct {
    char path[CONTENT_BANNER_IMAGE_BYTES], name[128];
    uint8_t *thumbnail;
    unsigned width, height;
    bool folder;
} banner_pick_item_t;
static banner_pick_item_t s_banner_items[BANNER_PICK_ITEMS];
static char s_banner_directory[CONTENT_BANNER_IMAGE_BYTES];
static int s_banner_image_page,s_banner_image_total,s_banner_image_count;
static int s_banner_thumb_next;
static int64_t s_banner_thumb_next_ms;
static bool s_banner_thumb_row_changed;
static EpdRect s_banner_thumb_area;
static const char *const banner_image_notes[]={UI_MSG("支持 PNG、JPG/JPEG 格式。"),UI_MSG("推荐尺寸：684×320 像素。"),
    UI_MSG("其他尺寸将等比例缩放、居中裁切。"),UI_MSG("设置背景图会减慢首页加载速度")};

static bool banner_picker_page(void){return s_page==SETTINGS_BANNER_IMAGE||s_page==SETTINGS_BANNER_BROWSER;}
static int banner_image_note_top(void){return UI_NAV_PAGER_TOP-4*ui_text_line_height(UI_TEXT_CAPTION)-10;}
static EpdRect banner_image_cell(int index){
    const int width = 612 / BANNER_PICK_COLUMNS;
    const int height = (banner_image_note_top() - 42 - BANNER_PICK_TOP) / BANNER_PICK_ROWS;
    return (EpdRect){36 + index % BANNER_PICK_COLUMNS * width,
        BANNER_PICK_TOP + index / BANNER_PICK_COLUMNS * height, width, height};
}
static void banner_picker_clear(void){
    for(int i=0;i<BANNER_PICK_ITEMS;++i){free(s_banner_items[i].thumbnail);s_banner_items[i]=(banner_pick_item_t){0};}
    s_banner_image_count=s_banner_thumb_next=0;
    s_banner_thumb_next_ms=0;
    s_banner_thumb_row_changed=false;
    s_banner_thumb_area=(EpdRect){0};
}
static int banner_image_pages(void){
    return s_banner_image_total ? 1 + (s_banner_image_total - 1) / BANNER_PICK_ITEMS : 1;
}
static void banner_image_add(const char *path,const char *name,bool folder){
    int index=s_banner_image_total++;
    if(index<s_banner_image_page*BANNER_PICK_ITEMS||s_banner_image_count>=BANNER_PICK_ITEMS)return;
    banner_pick_item_t *item=&s_banner_items[s_banner_image_count++];
    ui_snprintf(item->path,sizeof(item->path),"%s",path);
    ui_snprintf(item->name,sizeof(item->name),"%.*s",(int)sizeof(item->name)-1,name);
    item->folder=folder;
}
static void banner_image_scan(void){
    banner_picker_clear();
    s_banner_image_total=0;
    struct stat legacy;
    if(!strcmp(s_banner_directory,PICO_BANNER_PATH)&&!banner_image_stat(PICO_BANNER_LEGACY_PATH,&legacy)&&S_ISDIR(legacy.st_mode))
        banner_image_add(PICO_BANNER_LEGACY_PATH,UI_MSG("旧版横幅"),true);
    // 文件夹优先，逐页枚举；不把整张卡的目录存入内存。/ Folders first; enumerate one page without retaining the whole card listing.
    for(int pass=0;pass<2;++pass){
        DIR *dir=opendir(s_banner_directory);if(!dir)break;struct dirent *entry;
        while((entry=readdir(dir))){
            if(entry->d_name[0]=='.')continue;
            char path[CONTENT_BANNER_IMAGE_BYTES];int len=ui_snprintf(path,sizeof(path),"%s/%s",s_banner_directory,entry->d_name);
            if(len<0||len>=(int)sizeof(path))continue;
            struct stat st;if(banner_image_stat(path,&st))continue;bool folder=S_ISDIR(st.st_mode);
            if(folder!=(pass==0))continue;
            if(!folder&&(!S_ISREG(st.st_mode)||st.st_size<=0||st.st_size>2*1024*1024||!content_banner_image_valid(path)))continue;
            banner_image_add(path,entry->d_name,folder);
        }
        closedir(dir);
    }
}
static void banner_picker_open(void){
    struct stat st;
    const char *path=PICO_BANNER_PATH;
    if(banner_image_stat(path,&st)||!S_ISDIR(st.st_mode))path=PICO_BANNER_LEGACY_PATH;
    if(banner_image_stat(path,&st)||!S_ISDIR(st.st_mode))path="/sdcard";
    ui_snprintf(s_banner_directory,sizeof(s_banner_directory),"%s",path);
    s_banner_image_page=0;banner_image_scan();s_notice[0]=0;s_page=SETTINGS_BANNER_IMAGE;
}
static void banner_heading(uint8_t *fb,int y,const char *text){ui_text_vc(fb,36,y,UI_TEXT_TITLE,text,EPD_DRAW_ALIGN_LEFT,false);}
static void banner_slider_draw(uint8_t *fb,int y,int value,int minimum,int maximum,bool enabled){
    int knob=72+(value-minimum)*540/(maximum-minimum);uint8_t color=enabled?0x44:0xbb;
    epd_fill_rect((EpdRect){72,y-2,540,4},0xcc,fb);epd_fill_rect((EpdRect){72,y-2,knob-72,4},color,fb);epd_fill_circle(knob,y,12,color,fb);
}
static void banner_toggle_draw(uint8_t *fb,int y,bool on){
    ui_text_vc(fb,648,y,UI_TEXT_BODY,on?UI_MSG("开启"):UI_MSG("关闭"),EPD_DRAW_ALIGN_RIGHT,false);
}
#define BANNER_HEIGHT_LEFT 228
#define BANNER_HEIGHT_WIDTH 408
static EpdRect banner_height_rect(int y){return (EpdRect){204,y-30,456,60};}
static int banner_height_from_x(int x,int minimum,int maximum){
    if(x<BANNER_HEIGHT_LEFT)x=BANNER_HEIGHT_LEFT;
    if(x>BANNER_HEIGHT_LEFT+BANNER_HEIGHT_WIDTH)x=BANNER_HEIGHT_LEFT+BANNER_HEIGHT_WIDTH;
    return minimum+((x-BANNER_HEIGHT_LEFT)*(maximum-minimum)+BANNER_HEIGHT_WIDTH/2)/BANNER_HEIGHT_WIDTH;
}
static void banner_height_draw(uint8_t *fb,int kind,int y,int value,int minimum,int maximum){
    if(s_banner_height_drag==kind)value=s_banner_height_value;
    int knob=BANNER_HEIGHT_LEFT+(value-minimum)*BANNER_HEIGHT_WIDTH/(maximum-minimum);
    epd_fill_rect((EpdRect){BANNER_HEIGHT_LEFT-12,y-2,BANNER_HEIGHT_WIDTH+24,4},0xcc,fb);
    epd_fill_rect((EpdRect){BANNER_HEIGHT_LEFT-12,y-2,knob-BANNER_HEIGHT_LEFT+12,4},0x44,fb);
    epd_fill_circle(knob,y,12,0x44,fb);
}
// 拖动只更新滑块，松手生成真实预览；取消手势不修改草稿。/ Track the thumb during drag; rasterize on release and leave drafts untouched on cancellation.
static app_redraw_t banner_height_gesture(const ui_gesture_event_t *ev,bool *handled){
    int kind=s_banner_height_drag;
    if(!kind&&s_banner_draft.show_date&&ui_rect_hit(banner_height_rect(640),ev->x0,ev->y0))kind=1;
    if(!kind&&s_banner_draft.show_text&&ui_rect_hit(banner_height_rect(banner_text_row_center(3)),ev->x0,ev->y0))kind=2;
    *handled=kind!=0;if(!kind)return APP_REDRAW_NONE;
    s_banner_height_row=kind==1?640:banner_text_row_center(3);
    if(ev->type==UI_GESTURE_CANCEL){s_banner_height_drag=0;return APP_REDRAW_AREA;}
    int minimum=kind==1?CONTENT_BANNER_DATE_MIN:0,maximum=kind==1?CONTENT_BANNER_DATE_MAX:CONTENT_BANNER_TEXT_MAX;
    int value=banner_height_from_x(ev->x,minimum,maximum);
    if(ev->type==UI_GESTURE_PRESS||ev->type==UI_GESTURE_MOVE){
        if(s_banner_height_drag==kind&&s_banner_height_value==value)return APP_REDRAW_NONE;
        s_banner_height_drag=kind;s_banner_height_value=value;return APP_REDRAW_AREA;
    }
    bool release=ev->type==UI_GESTURE_TAP||ev->type==UI_GESTURE_SWIPE_L||ev->type==UI_GESTURE_SWIPE_R||ev->type==UI_GESTURE_SWIPE_U||ev->type==UI_GESTURE_SWIPE_D;
    if(!release)return APP_REDRAW_NONE;
    s_banner_height_drag=0;content_banner_config_t next=s_banner_draft;
    if(kind==1)next.date_y=value;else next.text_y=value;
    (void)banner_preview_apply(&next,kind==2);return APP_REDRAW_PAGE;
}
static void banner_caption(uint8_t *fb,int y,const char *value){
    char shown[CONTENT_HOME_QUOTE_BYTES];strlcpy(shown,value,sizeof(shown));int px=ui_text_effective_px(UI_TEXT_CAPTION);
    for(char *c=shown;*c;++c)if(*c=='\n')*c=' ';
    while(shown[0]&&ui_text_fixed_width_px(px,shown)>340){
        size_t n=strlen(shown)-1;while(n&&((unsigned char)shown[n]&0xc0)==0x80)--n;shown[n]=0;
    }
    ui_text_vc(fb,648,y,UI_TEXT_CAPTION,shown,EPD_DRAW_ALIGN_RIGHT,false);
}
static void banner_footer_draw(uint8_t *fb,int i){
    EpdRect box=banner_footer(i);ui_fill_round_rect(fb,box,28,UI_GRAY_WHITE);ui_draw_round_rect(fb,box,28,UI_GRAY_BLACK);
    if(app_settings_language()==APP_LANGUAGE_EN){ui_text_fixed_vc(fb,box.x+box.width/2,box.y+box.height/2,ui_text_effective_px(UI_TEXT_BODY),i?UI_MSG("保存"):UI_MSG("取消"),EPD_DRAW_ALIGN_CENTER,false);return;}
    const char *first=i?UI_MSG("保"):UI_MSG("取"),*last=i?UI_MSG("存"):UI_MSG("消");int px=ui_text_effective_px(UI_TEXT_BODY);
    int advance=ui_text_fixed_width_px(px,first),width=advance+BANNER_FOOTER_TRACKING+ui_text_fixed_width_px(px,last);
    int x=box.x+(box.width-width)/2,y=box.y+box.height/2;
    ui_text_fixed_vc(fb,x,y,px,first,EPD_DRAW_ALIGN_LEFT,false);
    ui_text_fixed_vc(fb,x+advance+BANNER_FOOTER_TRACKING,y,px,last,EPD_DRAW_ALIGN_LEFT,false);
}
static void banner_editor_draw(uint8_t *fb){
    if(s_quote_preview)ui_bitmap_draw(fb,(EpdRect){0,UI_STATUS_HEIGHT,UI_LOCK_WIDTH,UI_HOME_MODULE_HEIGHT},s_quote_preview);
    else ui_text_vc(fb,UI_LOCK_WIDTH/2,UI_STATUS_HEIGHT+UI_HOME_MODULE_HEIGHT/2,UI_TEXT_BODY,UI_MSG("预览暂不可用"),EPD_DRAW_ALIGN_CENTER,false);
    epd_fill_rect((EpdRect){s_banner_draft.mode?0:36,UI_STATUS_HEIGHT+UI_HOME_MODULE_HEIGHT,s_banner_draft.mode?UI_LOCK_WIDTH:612,2},UI_GRAY_SECTION_LINE,fb);
    banner_heading(fb,414,UI_MSG("横幅编辑"));
    banner_heading(fb,476,UI_MSG("背景"));
    const char *name=strrchr(s_banner_draft.image,'/');name=name?name+1:s_banner_draft.image;
    char shown[sizeof(s_banner_draft.image)+8];ui_snprintf(shown,sizeof(shown),"%s  ›",s_banner_draft.mode?name:UI_MSG("无背景图"));fit_value(shown,360);
    ui_text_vc(fb,648,476,UI_TEXT_BODY,shown,EPD_DRAW_ALIGN_RIGHT,false);
    epd_fill_rect((EpdRect){36,520,612,1},UI_GRAY_ITEM_LINE,fb);
    banner_heading(fb,568,UI_MSG("日期"));banner_toggle_draw(fb,568,s_banner_draft.show_date);
    if(s_banner_draft.show_date){
        ui_text_vc(fb,36,640,UI_TEXT_BODY,UI_MSG("高度调节"),EPD_DRAW_ALIGN_LEFT,false);
        banner_height_draw(fb,1,640,banner_date_y(),CONTENT_BANNER_DATE_MIN,CONTENT_BANNER_DATE_MAX);
    }
    epd_fill_rect((EpdRect){36,688,612,1},UI_GRAY_ITEM_LINE,fb);
    banner_heading(fb,736,UI_MSG("文字"));banner_toggle_draw(fb,736,s_banner_draft.show_text);
    if(s_banner_draft.show_text){
        static const char *const labels[]={UI_MSG("编辑内容"),UI_MSG("选择字体"),UI_MSG("对齐方式"),UI_MSG("高度调节")};
        for(int i=0;i<4;++i){
            ui_text_vc(fb,36,banner_text_row_center(i),UI_TEXT_BODY,labels[i],EPD_DRAW_ALIGN_LEFT,false);
            if(i<3)epd_fill_rect((EpdRect){36,BANNER_TEXT_ROW_TOP+(i+1)*BANNER_TEXT_ROW_H,612,1},UI_GRAY_ITEM_LINE,fb);
        }
        banner_caption(fb,banner_text_row_center(0),s_banner_draft.text);
        banner_caption(fb,banner_text_row_center(1),quote_font_label(s_banner_draft.font[0]?s_banner_draft.font:quote_system_font_path()));
        for(int i=0;i<4;++i)quote_alignment_draw(fb,i,s_banner_draft.align==i);
        banner_height_draw(fb,2,banner_text_row_center(3),ui_banner_text_y(&s_banner_draft),0,CONTENT_BANNER_TEXT_MAX);
    }
    if(s_notice[0])ui_text_fixed_vc(fb,36,1060,16,s_notice,EPD_DRAW_ALIGN_LEFT,false);
    for(int i=0;i<2;++i)banner_footer_draw(fb,i);
    ui_nav_draw(fb,0);
}
static void banner_picker_draw_cell(uint8_t *fb,int index){
    const banner_pick_item_t *item=&s_banner_items[index];
    EpdRect cell=banner_image_cell(index);
    int text_height=ui_text_line_height(UI_TEXT_CAPTION);
    EpdRect box={cell.x+8,cell.y+7,cell.width-16,cell.height-text_height-19};
    if(!file_thumbnail_draw(fb,box,item->thumbnail,item->width,item->height))
        ui_draw_icon(fb,box.x+box.width/2,box.y+box.height/2,60,
                     item->folder?UI_ICON_FOLDER:UI_ICON_IMAGE,item->folder?UI_GRAY_BLACK:0x88);
    epd_draw_rect(box,UI_GRAY_ITEM_LINE,fb);
    if(!item->folder&&s_banner_draft.mode&&!strcmp(item->path,s_banner_draft.image))
        for(int d=2;d<=4;++d)
            epd_draw_rect((EpdRect){box.x-d,box.y-d,box.width+2*d,box.height+2*d},UI_GRAY_BLACK,fb);
    char name[sizeof(item->name)];
    ui_snprintf(name,sizeof(name),"%s",item->name);
    int px=ui_text_effective_px(UI_TEXT_CAPTION);
    while(*name&&ui_text_fixed_width_px(px,name)>box.width){
        size_t len=strlen(name)-1;
        while(len&&((unsigned char)name[len]&0xc0)==0x80)--len;
        name[len]=0;
    }
    ui_text_fixed_vc(fb,cell.x+cell.width/2,box.y+box.height+text_height/2+6,px,name,EPD_DRAW_ALIGN_CENTER,false);
}

// 首帧先显示目录；每次空闲只读一张，整行齐备后再局部刷新。
// Show the folder first; load one image per idle tick and refresh each completed row.
static app_redraw_t banner_picker_tick(app_ctx_t *ctx){
    if(s_banner_thumb_next>=s_banner_image_count||ctx->now_ms<s_banner_thumb_next_ms||
       ctx->pressed||ctx->released||ctx->consumed||(ctx->touch&&ctx->touch->touched))return APP_REDRAW_NONE;
    const int index=s_banner_thumb_next++;
    const int first=index-index%BANNER_PICK_COLUMNS;
    banner_pick_item_t *item=&s_banner_items[index];
    if(!item->folder){
        item->thumbnail=heap_caps_malloc(FILE_THUMB_BYTES,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
        if(item->thumbnail&&file_thumbnail_load(item->path,item->thumbnail,&item->width,&item->height)){
            s_banner_thumb_row_changed=true;
        }else{
            free(item->thumbnail);
            item->thumbnail=NULL;
        }
        s_banner_thumb_next_ms=esp_timer_get_time()/1000+120;
    }
    if((s_banner_thumb_next<first+BANNER_PICK_COLUMNS&&s_banner_thumb_next<s_banner_image_count)||
       !s_banner_thumb_row_changed)return APP_REDRAW_NONE;
    s_banner_thumb_row_changed=false;
    EpdRect row=banner_image_cell(first);
    row.width*=BANNER_PICK_COLUMNS;
    s_banner_thumb_area=row;
    epd_fill_rect(row,UI_GRAY_WHITE,ctx->fb);
    for(int i=first;i<s_banner_thumb_next;++i)banner_picker_draw_cell(ctx->fb,i);
    return APP_REDRAW_AREA;
}

static void banner_picker_finish(void){
    banner_picker_clear();
    s_page=SETTINGS_HOME_QUOTE;
}

static void banner_picker_draw(uint8_t *fb){
    back_header(fb,UI_MSG("选择背景图片"));
    EpdRect none={36,200,612,80};settings_option(fb,none,!s_banner_draft.mode);
    ui_text_vc(fb,48,240,UI_TEXT_BODY,UI_MSG("无背景图"),EPD_DRAW_ALIGN_LEFT,false);
    if(!s_banner_draft.mode)epd_fill_circle(609,240,6,UI_GRAY_BLACK,fb);
    char name[sizeof(s_banner_directory)];ui_snprintf(name,sizeof(name),"%s",s_banner_directory+7);if(!name[0])ui_snprintf(name,sizeof(name),"/");fit_value(name,410);
    ui_text_vc(fb,36,316,UI_TEXT_BODY,name,EPD_DRAW_ALIGN_LEFT,false);
    ui_text_vc(fb,648,316,UI_TEXT_BODY,UI_MSG("上一级"),EPD_DRAW_ALIGN_RIGHT,false);
    for(int i=0;i<s_banner_image_count;++i)banner_picker_draw_cell(fb,i);
    if(!s_banner_image_total)ui_text_vc(fb,342,500,UI_TEXT_BODY,UI_MSG("此文件夹内没有可用图片"),EPD_DRAW_ALIGN_CENTER,false);
    if(s_notice[0])ui_text_fixed_vc(fb,36,banner_image_note_top()-20,20,s_notice,EPD_DRAW_ALIGN_LEFT,false);
    int step=ui_text_line_height(UI_TEXT_CAPTION);
    for(int i=0;i<4;++i){
        int px=ui_text_fit_px(UI_TEXT_CAPTION,banner_image_notes[i],612,step);
        ui_text_fixed_vc_gray(fb,36,banner_image_note_top()+i*step+step/2,px,banner_image_notes[i],EPD_DRAW_ALIGN_LEFT,8,UI_INK_WHITE);
    }
    ui_nav_draw_pager(fb,s_banner_image_total,UI_MSG("项"),s_banner_image_page,banner_image_pages());ui_nav_draw(fb,0);
}
static app_redraw_t banner_picker_gesture(app_ctx_t *ctx,const ui_gesture_event_t *ev){
    if(ev->type!=UI_GESTURE_TAP)return APP_REDRAW_NONE;
    int nav=ui_nav_hit(ev->x0,ev->y0);if(nav>=0){ui_nav_request(ctx,nav);return APP_REDRAW_NONE;}
    if(settings_close_hit(ev)){banner_picker_finish();return APP_REDRAW_PAGE;}
    if(ev->y0>=200&&ev->y0<280){content_banner_config_t next=s_banner_draft;next.mode=0;if(banner_preview_apply(&next,false))banner_picker_finish();return APP_REDRAW_PAGE;}
    if(ev->y0>=286&&ev->y0<348&&ev->x0>=470){
        char *slash=strrchr(s_banner_directory,'/');if(slash&&slash>s_banner_directory+7)*slash=0;else ui_snprintf(s_banner_directory,sizeof(s_banner_directory),"/sdcard");
        s_banner_image_page=0;banner_image_scan();return APP_REDRAW_PAGE;
    }
    for(int direction=-1;direction<=1;direction+=2)if(ui_rect_hit(ui_nav_pager_rect(direction),ev->x0,ev->y0)){
        if(s_banner_image_page+direction<0||s_banner_image_page+direction>=banner_image_pages())return APP_REDRAW_NONE;
        s_banner_image_page+=direction;banner_image_scan();return APP_REDRAW_PAGE;
    }
    for(int i=0;i<s_banner_image_count;++i){
        EpdRect cell=banner_image_cell(i);
        if(!ui_rect_hit(cell,ev->x0,ev->y0)||!ui_rect_hit(cell,ev->x,ev->y))continue;
        if(s_banner_items[i].folder){ui_snprintf(s_banner_directory,sizeof(s_banner_directory),"%s",s_banner_items[i].path);s_banner_image_page=0;banner_image_scan();}
        else {content_banner_config_t next=s_banner_draft;next.mode=1;ui_snprintf(next.image,sizeof(next.image),"%s",s_banner_items[i].path);if(banner_preview_apply(&next,true))banner_picker_finish();}
        return APP_REDRAW_PAGE;
    }
    return APP_REDRAW_NONE;
}
static app_redraw_t banner_editor_cancel(app_ctx_t *ctx){
    if (s_banner_from_home) { ui_nav_request(ctx,0); return APP_REDRAW_NONE; }
    quote_preview_clear();
    s_page=SETTINGS_MAIN;
    return APP_REDRAW_PAGE;
}
static app_redraw_t banner_editor_gesture(app_ctx_t *ctx,const ui_gesture_event_t *ev){
    bool handled;app_redraw_t redraw=banner_height_gesture(ev,&handled);if(handled)return redraw;
    if(ev->type!=UI_GESTURE_TAP)return APP_REDRAW_NONE;
    int nav=ui_nav_hit(ev->x0,ev->y0);if(nav>=0){ui_nav_request(ctx,nav);return APP_REDRAW_NONE;}
    if(ui_rect_hit(banner_footer(0),ev->x0,ev->y0))return banner_editor_cancel(ctx);
    if(ui_rect_hit(banner_footer(1),ev->x0,ev->y0)){
        if(!banner_preview_apply(&s_banner_draft,true))return APP_REDRAW_PAGE;
        if(content_banner_save(&s_banner_draft)!=ESP_OK){strlcpy(s_notice,UI_MSG("保存失败，请重试"),sizeof(s_notice));return APP_REDRAW_PAGE;}
        s_quote_committed=true;ui_nav_request(ctx,0);return APP_REDRAW_NONE;
    }
    if(ev->y0>=438&&ev->y0<520){banner_picker_open();return APP_REDRAW_PAGE;}
    if(ev->x0>=536&&((ev->y0>=542&&ev->y0<594)||(ev->y0>=710&&ev->y0<762))){
        content_banner_config_t next=s_banner_draft;
        if(ev->y0<650)next.show_date=!next.show_date;else next.show_text=!next.show_text;
        (void)banner_preview_apply(&next,false);return APP_REDRAW_PAGE;
    }
    if(!s_banner_draft.show_text)return APP_REDRAW_NONE;
    if(ev->y0>=BANNER_TEXT_ROW_TOP&&ev->y0<BANNER_TEXT_ROW_TOP+BANNER_TEXT_ROW_H){home_quote_editor_open();return APP_REDRAW_PAGE;}
    if(ev->y0>=BANNER_TEXT_ROW_TOP+BANNER_TEXT_ROW_H&&ev->y0<BANNER_TEXT_ROW_TOP+2*BANNER_TEXT_ROW_H){quote_font_picker_open();return APP_REDRAW_PAGE;}
    for(int i=0;i<4;++i)if(ui_rect_hit(quote_alignment_rect(i),ev->x0,ev->y0)){
        content_banner_config_t next=s_banner_draft;next.align=i;
        (void)banner_preview_apply(&next,true);return APP_REDRAW_PAGE;
    }
    return APP_REDRAW_NONE;
}
