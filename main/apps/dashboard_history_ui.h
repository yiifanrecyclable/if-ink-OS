/* SPDX-License-Identifier: Apache-2.0
 * 中文：首页阅读打卡子页，按日分页并共用每日目标；只保留当前页数据。
 * English: Daily reading record pages and a shared daily target with a bounded page buffer.
 */
#include "reading_history_store.h"
#define HOME_HISTORY_MAX_ROWS 10
static bool s_history_open,s_history_target_open,s_history_target_error;
static int s_history_target_draft;
static unsigned s_history_slot=1;
static uint32_t s_history_first,s_history_today;
static int s_history_page,s_history_count;
static uint64_t s_history_seconds[HOME_HISTORY_MAX_ROWS];
static bool s_history_has_card,s_history_save_failed;

static EpdRect history_more_rect(home_geometry_t g) {
    EpdRect last = home_heatmap_cell(g, HOME_HEAT_COLS-1, 0);
    int x = last.x+last.width+8;
    return (EpdRect){x,g.week_y-24,UI_LOCK_WIDTH-20-x,48};
}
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
static void history_show(unsigned slot) {
    s_history_slot=slot;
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
enum {
    HISTORY_TARGET_CARD_TOP = UI_NAV_TOP - 288,
    HISTORY_TARGET_SLIDER_LEFT = 52,
    HISTORY_TARGET_SLIDER_RIGHT = UI_LOCK_WIDTH - 52,
};
static ui_action_card_t history_target_card(void) {
    return (ui_action_card_t){.top = HISTORY_TARGET_CARD_TOP, .close = {592, HISTORY_TARGET_CARD_TOP+4, 76, 76}};
}
static EpdRect history_target_confirm_rect(void) {
    EpdRect button = history_target_card().close;
    button.x -= button.width;
    return button;
}
static EpdRect history_target_step_rect(int direction) {
    return (EpdRect){direction<0 ? 36 : UI_LOCK_WIDTH-116, HISTORY_TARGET_CARD_TOP+88, 80, 78};
}
static EpdRect history_target_slider_rect(void) {
    return (EpdRect){36, UI_NAV_TOP-86, UI_LOCK_WIDTH-72, 70};
}
static EpdRect history_target_controls_rect(void) {
    return (EpdRect){0, HISTORY_TARGET_CARD_TOP+82, UI_LOCK_WIDTH, UI_NAV_TOP-HISTORY_TARGET_CARD_TOP-82};
}
static void history_target_draw_controls(uint8_t *fb) {
    EpdRect area = history_target_controls_rect();
    epd_fill_rect(area, UI_GRAY_WHITE, fb);
    char value[48];
    history_duration(value, sizeof(value), (uint64_t)s_history_target_draft*60);
    ui_text_vc(fb, UI_LOCK_WIDTH/2, HISTORY_TARGET_CARD_TOP+127, UI_TEXT_TITLE, value, EPD_DRAW_ALIGN_CENTER, false);
    for (int direction=-1; direction<=1; direction+=2) {
        EpdRect button = history_target_step_rect(direction);
        int x = button.x+button.width/2, y = button.y+button.height/2;
        int next = s_history_target_draft + direction*CONTENT_READING_TARGET_STEP;
        uint8_t ink = content_reading_target_valid((unsigned)next) ? UI_GRAY_BLACK : UI_GRAY_LIGHT;
        epd_fill_rect((EpdRect){x-11, y-2, 23, 5}, ink, fb);
        if (direction>0) epd_fill_rect((EpdRect){x-2, y-11, 5, 23}, ink, fb);
    }
    if (s_history_target_error)
        ui_text_vc(fb, UI_LOCK_WIDTH/2, HISTORY_TARGET_CARD_TOP+178, UI_TEXT_CAPTION,
                   UI_MSG("保存失败，请重试"), EPD_DRAW_ALIGN_CENTER, false);
    EpdRect slider = history_target_slider_rect();
    int y = slider.y+slider.height/2;
    int width = HISTORY_TARGET_SLIDER_RIGHT-HISTORY_TARGET_SLIDER_LEFT;
    int offset = (s_history_target_draft-CONTENT_READING_TARGET_MIN)*width /
                 (CONTENT_READING_TARGET_MAX-CONTENT_READING_TARGET_MIN);
    epd_fill_rect((EpdRect){HISTORY_TARGET_SLIDER_LEFT, y-3, width, 6}, UI_GRAY_ITEM_LINE, fb);
    if (offset>0) epd_fill_rect((EpdRect){HISTORY_TARGET_SLIDER_LEFT, y-3, offset, 6}, UI_GRAY_BLACK, fb);
    epd_fill_circle(HISTORY_TARGET_SLIDER_LEFT+offset, y, 13, UI_GRAY_BLACK, fb);
}
static void history_target_draw(uint8_t *fb) {
    ui_action_card_t card = history_target_card();
    ui_nav_draw_action_card(fb, card);
    ui_nav_close_in(fb, card.close);
    ui_text_vc(fb, 36, card.close.y+card.close.height/2, UI_TEXT_TITLE,
               UI_MSG("目标设定"), EPD_DRAW_ALIGN_LEFT, false);
    EpdRect confirm = history_target_confirm_rect();
    int x = confirm.x+confirm.width/2, y = confirm.y+confirm.height/2;
    for (int i=-1; i<=1; ++i) {
        epd_draw_line(x-12, y+i, x-4, y+8+i, UI_GRAY_BLACK, fb);
        epd_draw_line(x-4, y+8+i, x+12, y-8+i, UI_GRAY_BLACK, fb);
    }
    ui_hairline(fb, HISTORY_TARGET_CARD_TOP+80, 36, UI_LOCK_WIDTH-72, UI_GRAY_ITEM_LINE);
    history_target_draw_controls(fb);
}
static void history_render(uint8_t *fb) {
    ui_clear_page(fb);ui_nav_status(fb);
    unsigned target=s_home_targets[s_history_slot];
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
        ui_draw_progress_ticks(fb,38,top+ui_text_line_height(UI_TEXT_BODY)+12,UI_LOCK_WIDTH-76,
                               s_history_seconds[row],(uint64_t)target*60);
        epd_fill_rect((EpdRect){36,top+history_row_height()-12,612,1},UI_GRAY_ITEM_LINE,fb);
    }
    if(!s_history_today)ui_text_vc(fb,342,440,UI_TEXT_BODY,UI_MSG("请先设置日期与时间"),EPD_DRAW_ALIGN_CENTER,false);
    if(!s_history_has_card)ui_text_vc(fb,342,UI_NAV_PAGER_TOP-24,UI_TEXT_CAPTION,UI_MSG("未挂载TF卡，仅显示近期记录"),EPD_DRAW_ALIGN_CENTER,false);
    else if(s_history_save_failed)ui_text_vc(fb,342,UI_NAV_PAGER_TOP-24,UI_TEXT_CAPTION,UI_MSG("TF卡记录保存失败，近期记录仍保留"),EPD_DRAW_ALIGN_CENTER,false);
    ui_nav_draw_pager(fb,history_count(),UI_MSG("天"),s_history_page,history_pages());ui_nav_draw(fb,0);
    if (s_history_target_open) history_target_draw(fb);
}
static app_redraw_t history_turn(int direction) {
    int next=s_history_page+direction;if(next<0||next>=history_pages())return APP_REDRAW_NONE;
    s_history_page=next;history_load_page();return APP_REDRAW_PAGE;
}
static app_redraw_t history_back(void){if(s_history_target_open)s_history_target_open=false;else s_history_open=false;return APP_REDRAW_PAGE;}
static bool history_target_tap(EpdRect rect, const ui_gesture_event_t *ev) {
    return ui_rect_hit(rect, ev->x0, ev->y0) && ui_rect_hit(rect, ev->x, ev->y);
}
static app_redraw_t history_target_redraw(app_ctx_t *ctx) {
    s_area = history_target_controls_rect();
    history_target_draw_controls(ctx->fb);
    return APP_REDRAW_AREA;
}
static app_redraw_t history_target_adjust(app_ctx_t *ctx, int minutes) {
    if (minutes == s_history_target_draft || !content_reading_target_valid((unsigned)minutes))
        return APP_REDRAW_NONE;
    s_history_target_draft = minutes;
    s_history_target_error = false;
    return history_target_redraw(ctx);
}
static app_redraw_t history_target_gesture(app_ctx_t *ctx, const ui_gesture_event_t *ev) {
    if (ui_rect_hit(history_target_slider_rect(), ev->x0, ev->y0)) {
        if (ev->type == UI_GESTURE_CANCEL || ev->type == UI_GESTURE_LONG_PRESS)
            return APP_REDRAW_NONE;
        int x = ev->x;
        if (x < HISTORY_TARGET_SLIDER_LEFT) x = HISTORY_TARGET_SLIDER_LEFT;
        if (x > HISTORY_TARGET_SLIDER_RIGHT) x = HISTORY_TARGET_SLIDER_RIGHT;
        int width = HISTORY_TARGET_SLIDER_RIGHT-HISTORY_TARGET_SLIDER_LEFT;
        int steps = (CONTENT_READING_TARGET_MAX-CONTENT_READING_TARGET_MIN)/CONTENT_READING_TARGET_STEP;
        int step = ((x-HISTORY_TARGET_SLIDER_LEFT)*steps + width/2)/width;
        return history_target_adjust(ctx, CONTENT_READING_TARGET_MIN+step*CONTENT_READING_TARGET_STEP);
    }
    if (ev->type != UI_GESTURE_TAP) return APP_REDRAW_NONE;
    if (history_target_tap(history_target_card().close, ev)) return history_back();
    if (history_target_tap(history_target_confirm_rect(), ev)) {
        if (s_history_target_draft == s_home_targets[s_history_slot] ||
            content_home_widget_target_set(s_history_slot,(unsigned)s_history_target_draft) == ESP_OK) {
            s_home_targets[s_history_slot]=(uint8_t)s_history_target_draft;
            return history_back();
        }
        if (s_history_target_error) return APP_REDRAW_NONE;
        s_history_target_error = true;
        return history_target_redraw(ctx);
    }
    for (int direction=-1; direction<=1; direction+=2) {
        if (history_target_tap(history_target_step_rect(direction), ev))
            return history_target_adjust(ctx, s_history_target_draft+direction*CONTENT_READING_TARGET_STEP);
    }
    return APP_REDRAW_NONE;
}
static app_redraw_t history_gesture(app_ctx_t *ctx,const ui_gesture_event_t *ev) {
    if (s_history_target_open) return history_target_gesture(ctx, ev);
    if(ev->type!=UI_GESTURE_TAP)return APP_REDRAW_NONE;
    int tab=ui_nav_hit(ev->x0,ev->y0);if(tab>=0){
        if(!tab){s_history_open=s_history_target_open=false;return APP_REDRAW_PAGE;}
        ui_nav_request(ctx,tab);return APP_REDRAW_NONE;
    }
    if(ui_nav_subpage_close_hit(ev))return history_back();
    if(history_target_tap(history_target_rect(),ev)){
        s_history_target_draft=s_home_targets[s_history_slot];
        s_history_target_open=true;s_history_target_error=false;return APP_REDRAW_PAGE;
    }
    for(int direction=-1;direction<=1;direction+=2)if(ui_rect_hit(ui_nav_pager_rect(direction),ev->x0,ev->y0))return history_turn(direction);
    return APP_REDRAW_NONE;
}
