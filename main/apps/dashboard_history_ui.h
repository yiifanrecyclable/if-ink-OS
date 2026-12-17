/* SPDX-License-Identifier: Apache-2.0
 * 中文：首页阅读打卡子页，按日分页并共用每日目标；只保留当前页数据。
 * English: Daily reading record pages and a shared daily target with a bounded page buffer.
 */
#include "reading_history_store.h"
#define HOME_HISTORY_MAX_ROWS 10
static bool s_history_open,s_history_target_open,s_history_target_error;
static uint32_t s_history_first,s_history_today;
static int s_history_page,s_history_count;
static uint64_t s_history_seconds[HOME_HISTORY_MAX_ROWS];
static bool s_history_has_card,s_history_save_failed;

static EpdRect history_more_rect(void){return (EpdRect){504,home_geometry().heat_title-40,160,80};}
static EpdRect history_target_rect(void){
    EpdRect close = ui_nav_subpage_close_rect();
    return (EpdRect){468,close.y,196,close.height};
}
static int history_list_top(void){return UI_STATUS_HEIGHT+126;}
static int history_row_height(void) {
    int height=ui_text_line_height(UI_TEXT_BODY)+52;
    return height<92?92:height;
}
static int history_rows(void) {
    int rows=(UI_NAV_PAGER_TOP-history_list_top())/history_row_height();
    if(rows<1)rows=1;
    if(rows>HOME_HISTORY_MAX_ROWS)rows=HOME_HISTORY_MAX_ROWS;
    return rows;
}
static int history_count(void) {
    return s_history_today?(int)(s_history_today-s_history_first)+1:0;
}
static int history_pages(void){int count=history_count();return count?(count+history_rows()-1)/history_rows():1;}
static uint64_t history_day_seconds(uint32_t day,uint32_t archived) {
    if(day>s_history_today)return 0;
    uint32_t recent=0;
    if(s_reading_days_valid&&day<=s_reading_end_day&&s_reading_end_day-day<30)
        recent=s_reading_days[29-(s_reading_end_day-day)];
    return archived>recent?archived:recent;
}
static void history_load_page(void) {
    int pages=history_pages();if(s_history_page>=pages)s_history_page=pages-1;if(s_history_page<0)s_history_page=0;
    memset(s_history_seconds,0,sizeof(s_history_seconds));
    int remaining=history_count()-s_history_page*history_rows();
    s_history_count=remaining<history_rows()?remaining:history_rows();if(s_history_count<0)s_history_count=0;
    if(!s_history_count)return;
    uint32_t newest=s_history_today-(uint32_t)(s_history_page*history_rows());
    uint32_t oldest=newest-(uint32_t)(s_history_count-1);
    uint32_t days[HOME_HISTORY_MAX_ROWS];
    reading_history_range(oldest,(unsigned)s_history_count,days);
    for(int row=0;row<s_history_count;++row){
        uint32_t day=newest-(uint32_t)row;
        s_history_seconds[row]=history_day_seconds(day,days[day-oldest]);
    }
}
static void history_show(void) {
    s_history_save_failed=!book_reading_archive_days();
    s_history_today=s_reading_days_valid?s_reading_end_day:0;
    s_history_first=reading_history_first(s_history_today);
    for(unsigned i=0;i<30&&s_reading_days_valid;++i)if(s_reading_days[i]){
        uint32_t day=s_reading_end_day-(29-i);
        if(!s_history_first||day<s_history_first)s_history_first=day;
    }
    if(!s_history_first)s_history_first=s_history_today;
    read_pico_sd_info_t sd={0};s_history_has_card=read_pico_sd_get_info(&sd)==ESP_OK&&sd.mounted;
    s_history_open=true;s_history_target_open=s_history_target_error=false;s_history_page=0;history_load_page();
}
static void history_duration(char *out,size_t cap,uint64_t seconds) {
    ui_snprintf(out,cap,UI_MSG("%llu分钟"),(unsigned long long)(seconds/60));
}
static void history_date(char *out,size_t cap,uint32_t day) {
    time_t stamp=(time_t)((uint64_t)day*86400);struct tm date;gmtime_r(&stamp,&date);
    static const char *weekdays[]={UI_MSG("周一"),UI_MSG("周二"),UI_MSG("周三"),UI_MSG("周四"),UI_MSG("周五"),UI_MSG("周六"),UI_MSG("周日")};
    ui_snprintf(out,cap,"%04d-%02d-%02d %s",date.tm_year+1900,date.tm_mon+1,date.tm_mday,weekdays[(day+3)%7]);
}
// 达标后只截满图形，实际分钟仍完整显示；各页与首页共用同一个目标。
// Saturate the graphic at the shared Home/list target while retaining the full measured duration.
static int history_bar_width(uint64_t seconds,unsigned minutes) {
    uint64_t target=(uint64_t)minutes*60;
    if(!target||!seconds)return 0;
    if(seconds>=target)return 612;
    return (int)((seconds*612+target-1)/target);
}
static int history_target_row_height(void){int h=ui_text_line_height(UI_TEXT_BODY)+36;return h<104?104:h;}
static EpdRect history_target_row(int index){return (EpdRect){36,history_list_top()+index*history_target_row_height(),612,history_target_row_height()};}
static void history_render(uint8_t *fb) {
    ui_clear_page(fb);ui_nav_status(fb);
    unsigned target=content_reading_target_minutes();
    if(s_history_target_open){
        ui_nav_subpage_header(fb,UI_MSG("目标设定"),ui_text_effective_px(UI_TEXT_TITLE));
        for(int i=0;i<6;++i){
            unsigned minutes=(unsigned)(i+1)*30;EpdRect row=history_target_row(i);char label[48];
            history_duration(label,sizeof(label),(uint64_t)minutes*60);
            ui_text_vc(fb,36,row.y+row.height/2,UI_TEXT_BODY,label,EPD_DRAW_ALIGN_LEFT,false);
            ui_draw_round_rect(fb,(EpdRect){606,row.y+row.height/2-14,28,28},0,UI_GRAY_BLACK);
            if(target==minutes)epd_fill_rect((EpdRect){613,row.y+row.height/2-7,14,14},UI_GRAY_BLACK,fb);
            epd_fill_rect((EpdRect){36,row.y+row.height-1,612,1},UI_GRAY_ITEM_LINE,fb);
        }
        if(s_history_target_error)ui_text_vc(fb,342,UI_NAV_PAGER_TOP-24,UI_TEXT_CAPTION,UI_MSG("保存失败，请重试"),EPD_DRAW_ALIGN_CENTER,false);
        ui_nav_draw(fb,0);return;
    }
    EpdRect target_button = history_target_rect();
    const char *title = UI_MSG("阅读打卡");
    int title_width = 2*(target_button.x - UI_LOCK_WIDTH/2 - 8);
    ui_nav_subpage_header(fb,title,ui_text_fit_px(UI_TEXT_TITLE,title,title_width,target_button.height));
    int target_px=ui_text_fit_px(UI_TEXT_BODY,UI_MSG("目标设定"),180,ui_text_line_height(UI_TEXT_BODY));
    ui_text_fixed_vc(fb,648,target_button.y+target_button.height/2,target_px,UI_MSG("目标设定"),EPD_DRAW_ALIGN_RIGHT,false);
    for(int row=0;row<s_history_count;++row){
        int top=history_list_top()+row*history_row_height();
        uint32_t day=s_history_today-(uint32_t)(s_history_page*history_rows()+row);
        char date[80],duration[64];history_date(date,sizeof(date),day);history_duration(duration,sizeof(duration),s_history_seconds[row]);
        int duration_px=ui_text_effective_px(UI_TEXT_BODY),duration_w=ui_text_fixed_width_px(duration_px,duration);
        int date_px=ui_text_fit_px(UI_TEXT_BODY,date,612-duration_w-24,ui_text_line_height(UI_TEXT_BODY));
        ui_text_fixed_vc(fb,36,top+ui_text_line_height(UI_TEXT_BODY)/2,date_px,date,EPD_DRAW_ALIGN_LEFT,false);
        ui_text_fixed_vc(fb,648,top+ui_text_line_height(UI_TEXT_BODY)/2,duration_px,duration,EPD_DRAW_ALIGN_RIGHT,false);
        EpdRect bar={36,top+ui_text_line_height(UI_TEXT_BODY)+12,612,12};ui_fill_round_rect(fb,bar,6,0xee);
        bar.width=history_bar_width(s_history_seconds[row],target);if(bar.width)ui_fill_round_rect(fb,bar,6,0x44);
        epd_fill_rect((EpdRect){36,top+history_row_height()-12,612,1},UI_GRAY_ITEM_LINE,fb);
    }
    if(!s_history_today)ui_text_vc(fb,342,440,UI_TEXT_BODY,UI_MSG("请先设置日期与时间"),EPD_DRAW_ALIGN_CENTER,false);
    if(!s_history_has_card)ui_text_vc(fb,342,UI_NAV_PAGER_TOP-24,UI_TEXT_CAPTION,UI_MSG("未挂载TF卡，仅显示近期记录"),EPD_DRAW_ALIGN_CENTER,false);
    else if(s_history_save_failed)ui_text_vc(fb,342,UI_NAV_PAGER_TOP-24,UI_TEXT_CAPTION,UI_MSG("TF卡记录保存失败，近期记录仍保留"),EPD_DRAW_ALIGN_CENTER,false);
    ui_nav_draw_pager(fb,history_count(),UI_MSG("天"),s_history_page,history_pages());ui_nav_draw(fb,0);
}
static app_redraw_t history_turn(int direction) {
    int next=s_history_page+direction;if(next<0||next>=history_pages())return APP_REDRAW_NONE;
    s_history_page=next;history_load_page();return APP_REDRAW_PAGE;
}
static app_redraw_t history_back(void){if(s_history_target_open)s_history_target_open=false;else s_history_open=false;return APP_REDRAW_PAGE;}
static app_redraw_t history_gesture(app_ctx_t *ctx,const ui_gesture_event_t *ev) {
    if(ev->type!=UI_GESTURE_TAP)return APP_REDRAW_NONE;
    int tab=ui_nav_hit(ev->x0,ev->y0);if(tab>=0){
        if(!tab){s_history_open=s_history_target_open=false;return APP_REDRAW_PAGE;}
        ui_nav_request(ctx,tab);return APP_REDRAW_NONE;
    }
    if(s_history_target_open){
        if(ui_nav_subpage_close_hit(ev))return history_back();
        for(int i=0;i<6;++i)if(ui_rect_hit(history_target_row(i),ev->x0,ev->y0)){
            if(content_reading_target_set((unsigned)(i+1)*30)!=ESP_OK){s_history_target_error=true;return APP_REDRAW_PAGE;}
            s_history_target_open=false;return APP_REDRAW_PAGE;
        }
        return APP_REDRAW_NONE;
    }
    if(ui_nav_subpage_close_hit(ev))return history_back();
    EpdRect target_button=history_target_rect();
    if(ui_rect_hit(target_button,ev->x0,ev->y0)&&ui_rect_hit(target_button,ev->x,ev->y)){
        s_history_target_open=true;s_history_target_error=false;return APP_REDRAW_PAGE;
    }
    for(int direction=-1;direction<=1;direction+=2)if(ui_rect_hit(ui_nav_pager_rect(direction),ev->x0,ev->y0))return history_turn(direction);
    return APP_REDRAW_NONE;
}
