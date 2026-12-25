/* SPDX-License-Identifier: Apache-2.0
 * 中文：设置中选择首页组件，详细编辑留在首页长按入口。
 * English: Choose the widget kind in Settings. Detailed editing starts from a hold on Home.
 */
#include "bundled_assets.h"

static uint8_t *s_widget_banner_thumb;
static unsigned s_widget_banner_w,s_widget_banner_h;
static home_widget_t s_widget_selected;

static bool home_widget_picker_page(void) {
    return s_page==SETTINGS_HOME_WIDGET_A || s_page==SETTINGS_HOME_WIDGET_B;
}
static void home_widget_picker_clear(void) {
    free(s_widget_banner_thumb);
    s_widget_banner_thumb=NULL;
}
static bool home_widget_default_thumb(uint8_t *out) {
    enum { W=172, H=76 };
    size_t bytes=0;
    uint8_t *encoded=bundled_banner_png(&bytes);
    uint8_t *gray=encoded?malloc(W*H):NULL;
    bool ok=gray&&book_image_grayscale(encoded,bytes,true,W,H,gray);
    if(ok){
        for(size_t i=0;i<W*H;i+=2)out[i/2]=(uint8_t)((gray[i]&0xf0)|(gray[i+1]>>4));
        s_widget_banner_w=W;
        s_widget_banner_h=H;
    }
    free(gray);
    free(encoded);
    return ok;
}
static void home_widget_picker_open(unsigned slot) {
    home_widget_picker_clear();
    s_page=slot?SETTINGS_HOME_WIDGET_B:SETTINGS_HOME_WIDGET_A;
    s_notice[0]=0;
    s_widget_selected=content_home_widget(slot);
    s_widget_banner_thumb=malloc(FILE_THUMB_BYTES);
    if(s_widget_banner_thumb&&!file_thumbnail_load(CONTENT_BANNER_DEFAULT_IMAGE,s_widget_banner_thumb,
                                                  &s_widget_banner_w,&s_widget_banner_h)&&
       !home_widget_default_thumb(s_widget_banner_thumb))
        home_widget_picker_clear();
}
static EpdRect home_widget_picker_row(int index) {
    return (EpdRect){36,172+index*144,612,144};
}
static void draw_widget_mini(uint8_t *fb,EpdRect box,home_widget_t widget) {
    epd_draw_rect(box,0xbb,fb);
    if(widget==HOME_WIDGET_BANNER) {
        if(!file_thumbnail_draw(fb,ui_inset_rect(box,2),s_widget_banner_thumb,s_widget_banner_w,s_widget_banner_h))
            ui_draw_icon(fb,box.x+42,box.y+box.height/2,38,UI_ICON_IMAGE,0x55);
        for(int row=0;row<2;++row)
            ui_text_fixed_vc_gray(fb,box.x+box.width-34,box.y+box.height/2-8+16*row,13,
                row?"随身携带":"我将宇宙",EPD_DRAW_ALIGN_CENTER,0,15);
        return;
    }
    int x0=box.x+24,y0=box.y+14,step=18,side=12,rows=4;
    if(widget==HOME_WIDGET_CALENDAR) {
        ui_text_fixed_vc_gray(fb,box.x+26,box.y+box.height/2,26,"24",EPD_DRAW_ALIGN_CENTER,0,15);
        epd_fill_rect((EpdRect){box.x+49,box.y+13,1,52},0xbb,fb);
        x0=box.x+59;y0=box.y+16;step=13;side=7;rows=5;
    }
    for(int row=0;row<rows;++row)for(int col=0;col<7;++col){
        const uint8_t ink=widget==HOME_WIDGET_CALENDAR?((row==3&&col==3)?0x11:0xbb):
            (uint8_t)(0x22+0x11*((5*row+3*col)%12));
        int y=widget==HOME_WIDGET_CALENDAR?y0+11*row:y0+16*row;
        epd_fill_rect((EpdRect){x0+step*col,y,side,side},ink,fb);
    }
}
static void home_widget_picker_draw(uint8_t *fb) {
    static const char *const names[]={UI_MSG("图文横幅"),UI_MSG("阅读记录"),UI_MSG("日历")};
    back_header(fb,s_page==SETTINGS_HOME_WIDGET_A?UI_MSG("首页组件A"):UI_MSG("首页组件B"));
    for(int i=0;i<HOME_WIDGET_COUNT;++i) {
        EpdRect row=home_widget_picker_row(i);
        draw_widget_mini(fb,(EpdRect){row.x+14,row.y+32,176,82},(home_widget_t)i);
        ui_text_vc(fb,row.x+214,row.y+72,UI_TEXT_BODY,names[i],EPD_DRAW_ALIGN_LEFT,false);
        ui_draw_round_checkbox(fb,row.x+580,row.y+72,(home_widget_t)i==s_widget_selected,UI_GRAY_BLACK);
        epd_fill_rect((EpdRect){row.x,row.y+row.height-1,row.width,1},UI_GRAY_ITEM_LINE,fb);
    }
    if(s_notice[0])ui_text_vc(fb,342,1030,UI_TEXT_CAPTION,s_notice,EPD_DRAW_ALIGN_CENTER,false);
    ui_nav_draw(fb,3);
}
static app_redraw_t home_widget_picker_tap(const ui_gesture_event_t *ev) {
    if(settings_close_hit(ev)){home_widget_picker_clear();s_page=SETTINGS_MAIN;return APP_REDRAW_PAGE;}
    for(int i=0;i<HOME_WIDGET_COUNT;++i){
        EpdRect row=home_widget_picker_row(i);
        if(!ui_rect_hit(row,ev->x0,ev->y0)||!ui_rect_hit(row,ev->x,ev->y))continue;
        if(s_widget_selected==(home_widget_t)i)return APP_REDRAW_NONE;
        if(content_home_widget_set(s_page==SETTINGS_HOME_WIDGET_B,(home_widget_t)i)==ESP_OK){
            s_widget_selected=(home_widget_t)i;
            s_notice[0]=0;
        } else {
            strlcpy(s_notice,UI_MSG("保存失败，请重试"),sizeof(s_notice));
        }
        return APP_REDRAW_PAGE;
    }
    return APP_REDRAW_NONE;
}
