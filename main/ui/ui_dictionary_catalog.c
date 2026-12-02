/* SPDX-License-Identifier: Apache-2.0 */
#include "ui_dictionary_catalog.h"

#include <stdio.h>
#include <string.h>
#include "app_transfer_mode.h"
#include "offline_dictionary.h"
#include "settings.h"
#include "standard_font_install.h"
#include "ui_download_wifi.h"
#include "ui_gesture.h"
#include "ui_kit.h"
#include "ui_nav.h"

extern const app_desc_t app_transfer;

static const char *const directions[DICTIONARY_PACKAGE_COUNT] = {
    [DICTIONARY_ECDICT] = UI_MSG("英→中"),
    [DICTIONARY_CC_CEDICT] = UI_MSG("中→英"),
    [DICTIONARY_IF_ZH] = UI_MSG("中→中"),
    [DICTIONARY_WORDNET] = UI_MSG("英→英"),
};
_Static_assert(DICTIONARY_PACKAGE_COUNT <= 32, "Dictionary selection uses a bit for each download");

static bool s_visible, s_waiting_wifi, s_wifi_returned, s_running, s_cancel;
static unsigned s_selected, s_batch;
static char s_defaults[2][DICTIONARY_NAME_MAX];
static int s_page, s_active = -1, s_last = -1, s_progress_dirty = -1;
static standard_font_file_t s_files[DICTIONARY_PACKAGE_COUNT];
static standard_font_status_t s_status[DICTIONARY_PACKAGE_COUNT];
static ui_download_wifi_t s_wifi;

bool ui_dictionary_catalog_visible(void) { return s_visible; }
bool ui_dictionary_catalog_wifi_pending(void) { return s_wifi.phase != DOWNLOAD_WIFI_IDLE; }

static void update_defaults(void) {
    dictionary_default("en",app_settings_dictionary_default(false),s_defaults[false]);
    dictionary_default("zh",app_settings_dictionary_default(true),s_defaults[true]);
}

static bool package_chinese(int index) { return !strcmp(dictionary_package_source(index),"zh"); }

void ui_dictionary_catalog_media_changed(void) {
    if (!s_visible) return;
    for (int i = 0; i < DICTIONARY_PACKAGE_COUNT; ++i) {
        s_files[i] = dictionary_package_file(i);
        if (s_files[i] != STANDARD_FONT_MISSING) s_selected &= ~(1u << i);
    }
    update_defaults();
}

void ui_dictionary_catalog_open(void) {
    s_visible = true;
    s_waiting_wifi = s_wifi_returned = s_running = s_cancel = false;
    s_selected = s_batch = 0;
    s_page = 0;
    s_active = s_last = s_progress_dirty = -1;
    memset(s_status,0,sizeof(s_status));
    ui_dictionary_catalog_media_changed();
}

void ui_dictionary_catalog_interrupt(void) {
    if (!s_visible) return;
    ui_download_wifi_cancel(&s_wifi);
    s_wifi_returned = false;
    s_running = false;
    if (s_active < 0) return;
    s_cancel = true;
    standard_font_stop();
}

void ui_dictionary_catalog_leave(void) {
    if (!s_visible || s_waiting_wifi) return;
    ui_dictionary_catalog_interrupt();
    s_visible = false;
}

void ui_dictionary_catalog_wifi_finished(bool returned) {
    if (!s_waiting_wifi) return;
    s_waiting_wifi = false;
    s_wifi_returned = returned;
}

static int row_height(void) {
    return ui_list_row_height(true) + 12;
}
enum { LIST_TOP = UI_PAGE_Y(201), PAGER_Y = UI_NAV_TOP - 280, PROGRESS_STEP = 5 };
static int rows(void) {
    return ui_list_visible_rows(LIST_TOP, ui_nav_page_arrow_rect(-1, PAGER_Y).y - 12, row_height());
}
static int pages(void) { return (DICTIONARY_PACKAGE_COUNT + rows() - 1) / rows(); }
static EpdRect item_rect(int row) { return (EpdRect){36,LIST_TOP+row*row_height(),612,row_height()}; }
static EpdRect default_rect(EpdRect row) {
    return (EpdRect){row.x+row.width-144,row.y+(row.height-48)/2,144,48};
}

static bool current_default(int index) {
    return s_files[index] == STANDARD_FONT_PRESENT &&
           !strcmp(dictionary_package_name(index),s_defaults[package_chinese(index)]);
}

static EpdRect action_rect(void) { return (EpdRect){36,UI_NAV_TOP-160,612,64}; }

static const char *status_text(void) {
    if (s_wifi.phase == DOWNLOAD_WIFI_START || s_wifi.phase == DOWNLOAD_WIFI_WAIT)
        return UI_MSG("正在连接已保存的 WiFi…");
    if (s_cancel && s_active >= 0) return UI_MSG("正在取消下载…");
    switch (s_last >= 0 ? s_status[s_last].state : STANDARD_FONT_IDLE) {
    case STANDARD_FONT_DOWNLOADING: return UI_MSG("正在下载词典…");
    case STANDARD_FONT_INSTALLED: return UI_MSG("词典已安装");
    case STANDARD_FONT_CANCELLED: return UI_MSG("已取消");
    case STANDARD_FONT_NETWORK_ERROR: return UI_MSG("下载失败，请检查 WiFi 后重试");
    case STANDARD_FONT_INVALID: return UI_MSG("词典校验失败，请重试");
    case STANDARD_FONT_WRITE_ERROR: return UI_MSG("无法保存词典，请检查 TF 卡");
    case STANDARD_FONT_MEDIA_ERROR: return UI_MSG("请插入可写入的 TF 卡");
    default: return s_files[0] == STANDARD_FONT_NO_CARD ? UI_MSG("请插入可写入的 TF 卡") : "";
    }
}

static void draw_item_detail(uint8_t *fb, EpdRect box, int index) {
    EpdRect choice = default_rect(box);
    int caption = ui_text_line_height(UI_TEXT_CAPTION);
    int caption_y = box.y + box.height / 2 + caption / 2 - 2;
    int bar_right = choice.x - 15;
    char detail[128];
    double size_mib = dictionary_package_size(index) / (1024.0 * 1024);
    const char *direction = ui_message(directions[index]);
    const char *status = s_files[index] == STANDARD_FONT_CONFLICT ? ui_message(UI_MSG("同名冲突")) : "";
    snprintf(detail,sizeof(detail),"%s  /  %.1f MiB%s%s",direction,size_mib,status[0] ? "  /  " : "",status);
    unsigned progress = s_status[index].percent;
    bool show_percent = index == s_active && s_status[index].busy && progress < 100;
    int reserve = show_percent ? ui_text_fixed_width_px(ui_text_effective_px(UI_TEXT_CAPTION),"100%") + 12 : 0;
    int detail_px = ui_text_fit_px(UI_TEXT_CAPTION,detail,bar_right - 108 - reserve,caption);
    ui_text_fixed_vc(fb,108,caption_y,detail_px,detail,EPD_DRAW_ALIGN_LEFT,false);
    if (s_batch & (1u << index)) {
        if (progress > 100) progress = 100;
        int bar_y = box.y + box.height - 15;
        int width = bar_right - 108;
        epd_fill_rect((EpdRect){108,bar_y,width,6},0xd0,fb);
        if (progress)
            epd_fill_rect((EpdRect){108,bar_y,(int)(progress * width / 100),6},UI_GRAY_BLACK,fb);
    }
    if (show_percent) {
        char percent[8];
        snprintf(percent,sizeof(percent),"%u%%",progress);
        ui_text_fixed_vc(fb,bar_right,caption_y,detail_px,percent,EPD_DRAW_ALIGN_RIGHT,false);
    }
}

static void draw_catalog_body(uint8_t *fb) {
    int per_page = rows();
    for (int row = 0; row < per_page; ++row) {
        int index = s_page * per_page + row;
        if (index >= DICTIONARY_PACKAGE_COUNT) break;
        EpdRect box = item_rect(row);
        int center = box.y + box.height / 2;
        bool installed = s_files[index] == STANDARD_FONT_PRESENT;
        bool checked = installed || (s_selected & (1u << index));
        uint8_t ink = installed || s_files[index] != STANDARD_FONT_MISSING ? 0x90 : UI_GRAY_BLACK;
        ui_draw_round_checkbox(fb, box.x+30, center, checked, ink);
        EpdRect choice = default_rect(box);
        const bool active = current_default(index), available = s_files[index] == STANDARD_FONT_PRESENT;
        if (active) ui_fill_round_rect(fb,choice,choice.height/2,UI_GRAY_BLACK);
        else ui_draw_round_rect(fb,choice,choice.height/2,available ? UI_GRAY_BLACK : 0xa0);
        const char *label = UI_MSG("默认");
        int label_px = ui_text_fit_px(UI_TEXT_CAPTION,label,choice.width-12,choice.height-10);
        ui_text_fixed_vc_gray(fb,choice.x+choice.width/2,center,label_px,label,
                              EPD_DRAW_ALIGN_CENTER,active ? 15 : available ? 0 : 9,active ? 0 : 15);

        int caption = ui_text_line_height(UI_TEXT_CAPTION);
        const char *title = dictionary_package_title(index);
        int title_px = ui_text_fit_px(UI_TEXT_BODY,title,choice.x-118,46);
        ui_text_fixed_vc(fb,108,center-caption/2-4,title_px,title,EPD_DRAW_ALIGN_LEFT,false);
        draw_item_detail(fb,box,index);
        ui_hairline(fb,box.y+box.height-1,box.x,box.width,UI_GRAY_ITEM_LINE);
    }
    if (pages() > 1) ui_nav_draw_page_arrows(fb,PAGER_Y,s_page,pages(),ui_text_effective_px(UI_TEXT_CAPTION));
    const char *status = status_text();
    if (status[0]) ui_text_vc(fb,342,UI_NAV_TOP-190,UI_TEXT_CAPTION,status,EPD_DRAW_ALIGN_CENTER,false);
    const bool downloading = s_running || s_active >= 0 || ui_dictionary_catalog_wifi_pending();
    const char *label = downloading ? UI_MSG("取消下载") : UI_MSG("下载词典");
    EpdRect button = action_rect();
    bool enabled = s_selected || downloading;
    ui_draw_round_rect(fb,button,10,enabled ? UI_GRAY_BLACK : UI_GRAY_ITEM_LINE);
    ui_text_fixed_vc_gray(fb,342,button.y+button.height/2,ui_text_effective_px(UI_TEXT_BODY),
                          label,EPD_DRAW_ALIGN_CENTER,enabled ? 0 : 9,15);
    const char *address = "https://ifink.revcloud.top/dictionary/";
    const char *guide = UI_MSG("选文件 → 生成 .ifdict → 放进 TF 卡 dictionaries 目录");
    ui_text_fixed_vc_gray(fb,342,UI_NAV_TOP-68,ui_text_fit_px(UI_TEXT_CAPTION,address,612,28),
                          address,EPD_DRAW_ALIGN_CENTER,5,15);
    ui_text_fixed_vc_gray(fb,342,UI_NAV_TOP-34,ui_text_fit_px(UI_TEXT_CAPTION,guide,612,28),
                          guide,EPD_DRAW_ALIGN_CENTER,5,15);
}

void ui_dictionary_catalog_draw(uint8_t *fb) {
    s_progress_dirty = -1;
    ui_nav_subpage_header(fb, UI_MSG("离线词典"), ui_text_effective_px(34));
    draw_catalog_body(fb);
    ui_nav_draw(fb,3);
    ui_download_wifi_draw(&s_wifi,fb);
}

EpdRect ui_dictionary_catalog_draw_update(uint8_t *fb) {
    int index = s_progress_dirty;
    s_progress_dirty = -1;
    if (index < 0) {
        EpdRect body = {0,LIST_TOP,UI_LOCK_WIDTH,UI_NAV_TOP-LIST_TOP};
        epd_fill_rect(body,UI_GRAY_WHITE,fb);
        draw_catalog_body(fb);
        return body;
    }

    int count = rows(), row = index - s_page * count;
    if (row < 0 || row >= count) return (EpdRect){0};
    EpdRect box = item_rect(row);
    int top = box.y + box.height / 2 - 2;
    EpdRect detail = {108,top,default_rect(box).x-108-10,box.y+box.height-1-top};
    epd_fill_rect(detail,UI_GRAY_WHITE,fb);
    draw_item_detail(fb,box,index);
    return detail;
}

app_redraw_t ui_dictionary_catalog_back(void) {
    if (ui_dictionary_catalog_wifi_pending()) {
        ui_download_wifi_cancel(&s_wifi);
        return APP_REDRAW_PAGE;
    }
    if (s_active >= 0 || s_running) {
        s_running = false;
        if (s_active >= 0) {
            s_cancel = true;
            standard_font_cancel();
        }
        return APP_REDRAW_AREA;
    }
    s_visible = false;
    return APP_REDRAW_PAGE;
}

app_redraw_t ui_dictionary_catalog_turn(int direction) {
    if (ui_dictionary_catalog_wifi_pending()) return APP_REDRAW_NONE;
    int next = s_page + direction;
    if (next < 0 || next >= pages()) return APP_REDRAW_NONE;
    s_page = next;
    return APP_REDRAW_PAGE;
}

static bool tapped(EpdRect r, const ui_gesture_event_t *ev) {
    return ui_rect_hit(r,ev->x0,ev->y0) && ui_rect_hit(r,ev->x,ev->y);
}

static void start_batch(void) {
    s_running = s_selected != 0;
    s_batch = s_selected;
    memset(s_status,0,sizeof(s_status));
}

app_redraw_t ui_dictionary_catalog_gesture(app_ctx_t *ctx, const ui_gesture_event_t *ev) {
    if (ev->type != UI_GESTURE_TAP) return APP_REDRAW_NONE;
    if (s_wifi.phase == DOWNLOAD_WIFI_PROMPT) {
        ui_download_wifi_action_t action = ui_download_wifi_prompt_tap(ev);
        if (action == DOWNLOAD_WIFI_CANCEL) return ui_dictionary_catalog_back();
        if (action == DOWNLOAD_WIFI_SETTINGS) {
            ui_download_wifi_cancel(&s_wifi);
            s_waiting_wifi = true;
            app_transfer_request_standard_font_wifi();
            ctx->request_app = &app_transfer;
        }
        return APP_REDRAW_NONE;
    }
    if (ui_nav_subpage_close_hit(ev)) return ui_dictionary_catalog_back();
    for (int direction = -1; direction <= 1; direction += 2)
        if (pages() > 1 && tapped(ui_nav_page_arrow_rect(direction,PAGER_Y),ev))
            return ui_dictionary_catalog_turn(direction);
    if (tapped(action_rect(),ev)) {
        if (s_active >= 0 || s_running || ui_dictionary_catalog_wifi_pending())
            return ui_dictionary_catalog_back();
        if (!s_selected) return APP_REDRAW_NONE;
        s_cancel = false;
        if (ui_download_wifi_begin(&s_wifi)) start_batch();
        return APP_REDRAW_AREA;
    }
    if (s_active >= 0 || s_running || s_waiting_wifi || ui_dictionary_catalog_wifi_pending())
        return APP_REDRAW_NONE;
    int per_page = rows();
    for (int row = 0; row < per_page; ++row) {
        int index = s_page*per_page + row;
        if (index >= DICTIONARY_PACKAGE_COUNT) break;
        EpdRect box = item_rect(row);
        if (!tapped(box,ev)) continue;
        EpdRect choice = default_rect(box);
        if (ev->x0 >= choice.x || ev->x >= choice.x) {
            if (s_files[index] != STANDARD_FONT_PRESENT || !tapped(choice,ev)) return APP_REDRAW_NONE;
            if (app_settings_set_dictionary_default(package_chinese(index),dictionary_package_name(index)) != ESP_OK)
                ui_nav_notice_show(UI_MSG("保存失败，请重试"),ctx->now_ms);
            else update_defaults();
            return APP_REDRAW_PAGE;
        }
        if (s_files[index] != STANDARD_FONT_MISSING) return APP_REDRAW_NONE;
        s_selected ^= 1u << index;
        return APP_REDRAW_PAGE;
    }
    return APP_REDRAW_NONE;
}

static app_redraw_t tick_batch(void) {
    if (s_active >= 0) {
        standard_font_status_t next = dictionary_package_status(s_active);
        if (next.busy) next.percent -= next.percent % PROGRESS_STEP;
        standard_font_status_t *status = &s_status[s_active];
        if (next.busy == status->busy && next.state == status->state && next.percent == status->percent)
            return APP_REDRAW_NONE;
        bool progress_only = next.busy && status->busy && next.state == status->state;
        *status = next;
        if (progress_only) {
            s_progress_dirty = s_active;
            return APP_REDRAW_AREA;
        }
        if (!next.busy) {
            s_files[s_active] = dictionary_package_file(s_active);
            update_defaults();
            if (s_files[s_active] == STANDARD_FONT_PRESENT) {
                s_selected &= ~(1u << s_active);
                app_settings_dismiss_dictionary_prompt();
            }
            if (next.state != STANDARD_FONT_INSTALLED || !s_selected) s_running = false;
            s_active = -1;
            s_cancel = false;
        }
        return APP_REDRAW_AREA;
    }
    if (!s_running) return APP_REDRAW_NONE;
    for (int i = 0; i < DICTIONARY_PACKAGE_COUNT; ++i) {
        if (!(s_selected & (1u << i))) continue;
        s_active = s_last = i;
        s_status[i] = (standard_font_status_t){.state=STANDARD_FONT_DOWNLOADING,.busy=true};
        dictionary_package_start(i);
        return APP_REDRAW_AREA;
    }
    s_running = false;
    return APP_REDRAW_AREA;
}

app_redraw_t ui_dictionary_catalog_tick(app_ctx_t *ctx) {
    if (!s_visible || ctx->pressed || ctx->released || ctx->consumed || (ctx->touch && ctx->touch->touched))
        return APP_REDRAW_NONE;
    if (s_wifi_returned) {
        s_wifi_returned = false;
        if (standard_font_wifi_ready()) start_batch();
        return APP_REDRAW_PAGE;
    }
    const ui_download_wifi_phase_t phase = s_wifi.phase;
    if (ui_download_wifi_tick(&s_wifi,ctx->now_ms)) {
        start_batch();
        return APP_REDRAW_PAGE;
    }
    if (phase != DOWNLOAD_WIFI_PROMPT && s_wifi.phase == DOWNLOAD_WIFI_PROMPT)
        return APP_REDRAW_PAGE;
    return tick_batch();
}

#ifdef PICO_HOST_SIMULATOR
unsigned simulator_dictionary_catalog_value(int item) {
    unsigned installed = 0, defaults = 0;
    for (int i = 0; i < DICTIONARY_PACKAGE_COUNT; ++i) {
        if (s_files[i] == STANDARD_FONT_PRESENT) installed |= 1u << i;
        if (current_default(i)) defaults |= 1u << i;
    }
    const unsigned values[] = {installed,s_selected,DICTIONARY_PACKAGE_COUNT,
        LIST_TOP,row_height(),rows(),action_rect().y + action_rect().height/2,s_last >= 0 ? s_status[s_last].state : 0,defaults,
        s_batch,s_status[0].percent,s_status[1].percent,s_status[2].percent,s_status[3].percent};
    return item >= 0 && item < (int)(sizeof(values)/sizeof(values[0])) ? values[item] : 0;
}
#endif
