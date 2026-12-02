/* SPDX-License-Identifier: Apache-2.0 */
#include "ui_standard_font.h"
#include <stdio.h>
#include <string.h>
#include "ui_dictionary_catalog.h"
#include "app_font_context.h"
#include "app_transfer_mode.h"
#include "book_index_cache.h"
#include "book_store.h"
#include "settings.h"
#include "standard_font_install.h"
#include "ttf_font.h"
#include "ui_download_wifi.h"
#include "ui_gesture.h"
#include "ui_kit.h"
#include "ui_nav.h"
#include "ui_pinyin.h"

extern const app_desc_t app_transfer;

static standard_font_owner_t s_owner;
static bool s_waiting_wifi, s_wifi_returned, s_cancelling;
static standard_font_file_t s_file;
static standard_font_status_t s_status;
static ui_download_wifi_t s_input_wifi;
static char s_input_version[UI_INPUT_DICTIONARY_VERSION_BYTES];
static char s_online_version[UI_INPUT_DICTIONARY_VERSION_BYTES];
static bool s_input_checked, s_input_requested;

bool ui_standard_font_visible(standard_font_owner_t owner) { return s_owner == owner; }
bool ui_input_dictionary_wifi_pending(void) { return s_input_wifi.phase != DOWNLOAD_WIFI_IDLE; }

static bool dictionary_offer(void) {
    return s_owner == STANDARD_DICTIONARY_HOME;
}

static standard_font_file_t resource_file(void) {
    if (s_owner == STANDARD_INPUT_SETTINGS) return input_dictionary_file();
    return dictionary_offer() ? standard_dictionary_file() : standard_font_file();
}

static void update_input_version(void) {
    if (s_owner != STANDARD_INPUT_SETTINGS) return;
    s_input_version[0] = 0;
    if (s_file == STANDARD_FONT_PRESENT &&
        !ui_input_dictionary_version(UI_INPUT_DICTIONARY_PATH,s_input_version))
        ui_input_dictionary_version(UI_INPUT_DICTIONARY_BACKUP,s_input_version);
}

void ui_standard_font_open(standard_font_owner_t owner) {
    s_owner = owner;
    s_file = resource_file();
    update_input_version();
    s_status = (standard_font_status_t){0};
    s_waiting_wifi = s_wifi_returned = s_cancelling = false;
    if (owner == STANDARD_INPUT_SETTINGS) {
        s_online_version[0] = 0;
        s_input_checked = s_input_requested = false;
    }
}

static void dismiss(void) {
    if (dictionary_offer()) app_settings_dismiss_dictionary_prompt();
    else if (s_owner != STANDARD_INPUT_SETTINGS) app_settings_dismiss_standard_font_prompt();
    s_owner = 0;
    s_waiting_wifi = s_wifi_returned = false;
}

static bool input_update_available(void) {
    unsigned online[3], installed[3];
    if (!ui_input_dictionary_version_parts(s_online_version,online)) return false;
    if (!ui_input_dictionary_version_parts(s_input_version,installed)) return true;
    for (int i=0; i<3; ++i)
        if (online[i] != installed[i]) return online[i] > installed[i];
    return false;
}

static bool can_download(void) {
    return s_file == STANDARD_FONT_MISSING ||
           (s_owner == STANDARD_INPUT_SETTINGS && s_file == STANDARD_FONT_PRESENT && input_update_available());
}

static void start_download(void) {
    s_file = resource_file();
    update_input_version();
    if (!can_download()) return;
    if (s_owner == STANDARD_INPUT_SETTINGS) input_dictionary_start();
    else standard_font_start();
    s_status = (standard_font_status_t){.state = STANDARD_FONT_DOWNLOADING, .busy = true};
}

static void check_input_version(void) {
    s_input_checked = true;
    s_online_version[0] = 0;
    input_dictionary_check();
    s_status = (standard_font_status_t){.state=STANDARD_FONT_CHECKING,.busy=true};
}

app_redraw_t ui_standard_font_back(void) {
    if (ui_input_dictionary_wifi_pending()) {
        ui_download_wifi_cancel(&s_input_wifi);
        s_input_requested = false;
    } else if (s_status.busy) {
        if (s_cancelling) return APP_REDRAW_NONE;
        s_cancelling = true;
        s_input_requested = false;
        standard_font_cancel();
    } else dismiss();
    return APP_REDRAW_PAGE;
}

void ui_standard_font_leave(standard_font_owner_t owner) {
    if (!ui_standard_font_visible(owner) || s_waiting_wifi) return;
    if (s_status.busy) standard_font_stop();
    if (owner == STANDARD_INPUT_SETTINGS) ui_download_wifi_cancel(&s_input_wifi);
    dismiss();
}

void ui_standard_font_interrupt(standard_font_owner_t owner) {
    if (!ui_standard_font_visible(owner)) return;
    if (owner == STANDARD_INPUT_SETTINGS) {
        ui_download_wifi_cancel(&s_input_wifi);
        s_wifi_returned = false;
        s_input_requested = false;
    }
    if (s_status.busy) standard_font_stop();
}

void ui_standard_font_media_changed(standard_font_owner_t owner, bool ready) {
    if (!ui_standard_font_visible(owner)) return;
    if (!ready) ui_standard_font_interrupt(owner);
    s_file = ready ? resource_file() : STANDARD_FONT_NO_CARD;
    update_input_version();
    if (!s_status.busy) s_status = (standard_font_status_t){0};
}

void ui_standard_font_wifi_finished(bool returned) {
    ui_dictionary_catalog_wifi_finished(returned);
    if (!s_waiting_wifi) return;
    s_waiting_wifi = false;
    if (returned) s_wifi_returned = true;
    else if (s_owner != STANDARD_INPUT_SETTINGS) dismiss();
    else s_input_requested = false;
}

app_redraw_t ui_standard_font_tick(app_ctx_t *ctx) {
    if (ctx->pressed || ctx->released || ctx->consumed || (ctx->touch && ctx->touch->touched))
        return APP_REDRAW_NONE;
    const ui_download_wifi_phase_t phase = s_input_wifi.phase;
    if (ui_download_wifi_tick(&s_input_wifi,ctx->now_ms)) {
        check_input_version();
        return APP_REDRAW_PAGE;
    }
    if (phase != DOWNLOAD_WIFI_PROMPT && s_input_wifi.phase == DOWNLOAD_WIFI_PROMPT)
        return APP_REDRAW_PAGE;
    if (s_wifi_returned) {
        s_wifi_returned = false;
        s_file = resource_file();
        update_input_version();
        if (standard_font_wifi_ready()) {
            if (s_owner == STANDARD_INPUT_SETTINGS) check_input_version();
            else start_download();
        } else s_input_requested = false;
        return APP_REDRAW_PAGE;
    }
    bool input = s_owner == STANDARD_INPUT_SETTINGS;
    if (input && !s_input_checked && !s_status.busy && !ui_input_dictionary_wifi_pending() &&
        standard_font_wifi_ready()) {
        check_input_version();
        return APP_REDRAW_PAGE;
    }
    if (!s_status.busy) return APP_REDRAW_NONE;

    standard_font_status_t next = input ? input_dictionary_status() : standard_font_status();
    unsigned step = input ? 5 : 10;
    if (next.busy) next.percent = next.percent / step * step;
    bool input_progress = input && next.busy && s_status.state == next.state;
    if (s_status.state == next.state && s_status.busy == next.busy && s_status.percent == next.percent)
        return APP_REDRAW_NONE;
    s_status = next;
    if (!next.busy) {
        s_cancelling = false;
        s_file = resource_file();
        update_input_version();
        if (input) {
            if (next.state == STANDARD_FONT_CHECKED) {
                snprintf(s_online_version,sizeof(s_online_version),"%s",input_dictionary_online_version());
                if (s_input_requested && can_download()) start_download();
            }
            s_input_requested = false;
        }
        if (!input && next.state == STANDARD_FONT_INSTALLED) {
            app_settings_dismiss_standard_font_prompt();
            app_font_activate_system();
            ttf_font_picker_invalidate();
            if (s_owner == STANDARD_FONT_SETTINGS)
                ttf_font_picker_begin(book_store_revision(),book_index_cache_epoch());
        }
    }
    return input_progress ? APP_REDRAW_AREA : APP_REDRAW_PAGE;
}

static const char *status_label(void) {
    if (s_cancelling) return UI_MSG("正在取消下载…");
    if (s_owner == STANDARD_INPUT_SETTINGS) {
        if (s_input_wifi.phase == DOWNLOAD_WIFI_START || s_input_wifi.phase == DOWNLOAD_WIFI_WAIT)
            return UI_MSG("正在连接已保存的 WiFi…");
        if (s_status.state == STANDARD_FONT_CHECKING) return UI_MSG("正在检查更新…");
        if (s_input_checked && !s_online_version[0] &&
            (s_status.state == STANDARD_FONT_INVALID || s_status.state == STANDARD_FONT_NETWORK_ERROR))
            return UI_MSG("无法获取在线词库版本");
        if (s_status.state == STANDARD_FONT_DOWNLOADING) return UI_MSG("正在下载输入法词库…");
        if (s_status.state == STANDARD_FONT_INVALID) return UI_MSG("词库校验失败，请重试");
        if (s_status.state == STANDARD_FONT_WRITE_ERROR) return UI_MSG("无法保存词库，请检查 TF 卡");
        if (s_status.state == STANDARD_FONT_INSTALLED) return UI_MSG("输入法词库已安装");
        if (s_file == STANDARD_FONT_CONFLICT) return UI_MSG("请检查 TF 卡中的同名词库");
        if (s_file == STANDARD_FONT_NO_CARD || s_status.state == STANDARD_FONT_MEDIA_ERROR)
            return UI_MSG("请插入可写入的 TF 卡");
        if (s_status.state == STANDARD_FONT_CANCELLED) return UI_MSG("已取消");
        if (s_status.state == STANDARD_FONT_NETWORK_ERROR) return UI_MSG("下载失败，请检查 WiFi 后重试");
        return "";
    }
    if (dictionary_offer()) {
        if (s_file == STANDARD_FONT_PRESENT) return UI_MSG("词典已安装");
        if (s_file == STANDARD_FONT_MISSING) return UI_MSG("选择要下载到 TF 卡的词典");
    }
    switch (s_status.state) {
    case STANDARD_FONT_DOWNLOADING: return UI_MSG("正在下载标准字库…");
    case STANDARD_FONT_INSTALLED: return UI_MSG("标准字库已安装");
    case STANDARD_FONT_CANCELLED: return UI_MSG("已取消");
    case STANDARD_FONT_NETWORK_ERROR: return UI_MSG("下载失败，请检查 WiFi 后重试");
    case STANDARD_FONT_INVALID: return UI_MSG("字体校验失败，请重试");
    case STANDARD_FONT_WRITE_ERROR: return UI_MSG("无法保存字体，请检查 TF 卡");
    default: break;
    }
    if (s_file == STANDARD_FONT_NO_CARD) return UI_MSG("请插入可写入的 TF 卡");
    if (s_file == STANDARD_FONT_CONFLICT) return UI_MSG("请检查 TF 卡中的同名字体");
    if (s_file == STANDARD_FONT_PRESENT) return UI_MSG("标准字库已安装");
    return UI_MSG("下载约 10.5 MB，保存到 TF 卡");
}

static bool ready_to_install(void) { return !s_status.busy && can_download(); }
static int action_count(void) { return ready_to_install() ? 2 : 1; }

static const EpdRect input_action = {36,UI_NAV_TOP-142,612,76};
static const EpdRect input_options[] = {{36,UI_PAGE_Y(206),612,88},{36,UI_PAGE_Y(294),612,88}};

EpdRect ui_input_dictionary_draw_update(uint8_t *fb) {
    EpdRect area = {36,UI_PAGE_Y(574),612,156};
    epd_fill_rect(area,UI_GRAY_WHITE,fb);
    const char *label = status_label();
    int px = ui_text_fit_px(UI_TEXT_BODY,label,area.width,50);
    ui_text_fixed_vc(fb,342,area.y+31,px,label,EPD_DRAW_ALIGN_CENTER,false);
    if (s_status.busy && s_status.state == STANDARD_FONT_DOWNLOADING) {
        char percent[16];
        snprintf(percent,sizeof(percent),"%u%%",s_status.percent);
        ui_text_vc(fb,342,area.y+86,UI_TEXT_CAPTION,percent,EPD_DRAW_ALIGN_CENTER,false);
        EpdRect bar = {area.x,area.y+118,area.width,8};
        epd_fill_rect(bar,0xcc,fb);
        bar.width = bar.width*(int)s_status.percent/100;
        if (bar.width) epd_fill_rect(bar,UI_GRAY_BLACK,fb);
    }
    return area;
}

static bool input_action_enabled(void) {
    return s_status.busy || ui_input_dictionary_wifi_pending() || can_download() ||
           (s_file == STANDARD_FONT_PRESENT && (!s_online_version[0] || !standard_font_wifi_ready()));
}

static const char *input_action_label(void) {
    if (s_status.state == STANDARD_FONT_CHECKING) return UI_MSG("取消");
    if (s_status.busy || ui_input_dictionary_wifi_pending()) return UI_MSG("取消下载");
    if (s_file != STANDARD_FONT_PRESENT) return UI_MSG("下载词库");
    if (input_update_available()) return UI_MSG("更新词库");
    return input_action_enabled() ? UI_MSG("检查更新") : UI_MSG("已是最新版本");
}

static const char *input_installed_label(void) {
    return s_input_version[0] ? s_input_version :
           s_file == STANDARD_FONT_PRESENT ? UI_MSG("早期版本") : UI_MSG("尚未安装");
}

static const char *input_online_label(void) {
    if (s_online_version[0]) return s_online_version;
    if (!standard_font_wifi_ready()) return UI_MSG("联网后检查");
    if (s_status.state == STANDARD_FONT_CHECKING) return UI_MSG("正在检查更新…");
    return UI_MSG("待确认");
}

#ifdef PICO_HOST_SIMULATOR
const char *simulator_input_dictionary_label(int item) {
    return ui_message(item == 0 ? input_installed_label() : item == 1 ? input_online_label() : input_action_label());
}
#endif

static void draw_input_version_row(uint8_t *fb,int y,const char *label,const char *value) {
    int label_px = ui_text_fit_px(UI_TEXT_BODY,label,360,60);
    int value_px = ui_text_fit_px(UI_TEXT_CAPTION,value,220,60);
    ui_text_fixed_vc(fb,36,y,label_px,label,EPD_DRAW_ALIGN_LEFT,false);
    ui_text_fixed_vc(fb,648,y,value_px,value,EPD_DRAW_ALIGN_RIGHT,false);
}

static void draw_input_dictionary(uint8_t *fb) {
    ui_nav_subpage_header(fb,UI_MSG("输入法"),ui_text_effective_px(34));
    const char *const options[] = {UI_MSG("中文词组候选"),UI_MSG("英文单词补全")};
    for (int i = 0; i < 2; ++i) {
        EpdRect row = input_options[i];
        const int center = row.y+row.height/2;
        ui_text_vc(fb,row.x,center,UI_TEXT_BODY,options[i],EPD_DRAW_ALIGN_LEFT,false);
        ui_text_vc(fb,row.x+row.width,center,UI_TEXT_BODY,
                   app_settings_input_suggestions(i) ? UI_MSG("开启") : UI_MSG("关闭"),
                   EPD_DRAW_ALIGN_RIGHT,false);
        ui_hairline(fb,row.y+row.height-1,row.x,row.width,UI_GRAY_ITEM_LINE);
    }
    draw_input_version_row(fb,UI_PAGE_Y(448),UI_MSG("已安装词库版本"),input_installed_label());
    draw_input_version_row(fb,UI_PAGE_Y(522),UI_MSG("在线词库版本"),input_online_label());
    ui_input_dictionary_draw_update(fb);
    const bool enabled = input_action_enabled();
    const char *label = input_action_label();
    ui_draw_round_rect(fb,input_action,10,enabled ? UI_GRAY_BLACK : UI_GRAY_ITEM_LINE);
    ui_text_fixed_vc_gray(fb,342,input_action.y+input_action.height/2,ui_text_effective_px(UI_TEXT_BODY),
                          label,EPD_DRAW_ALIGN_CENTER,enabled ? 0 : 9,15);
    ui_nav_draw(fb,3);
    ui_download_wifi_draw(&s_input_wifi,fb);
}

void ui_standard_font_draw(uint8_t *fb) {
    if (s_owner == STANDARD_INPUT_SETTINGS) { draw_input_dictionary(fb); return; }
    ui_action_card_t card = ui_nav_action_card(s_status.busy ? 54 : 30);
    ui_nav_draw_action_card(fb,card);
    ui_text_vc(fb,36,card.top+45,UI_TEXT_HEADING,
               dictionary_offer() ? UI_MSG("离线词典") : UI_MSG("安装标准字库"),EPD_DRAW_ALIGN_LEFT,false);
    const char *label = status_label();
    int px = ui_text_fit_px(UI_TEXT_BODY,label,612,54);
    ui_text_fixed_vc(fb,36,card.top+112,px,label,EPD_DRAW_ALIGN_LEFT,false);
    if (s_status.busy) {
        int y = ui_nav_action_button(0,1).y - 31;
        epd_fill_rect((EpdRect){36,y,612,6},0xcc,fb);
        if (s_status.percent) epd_fill_rect((EpdRect){36,y,(int)s_status.percent*612/100,6},UI_GRAY_BLACK,fb);
    }
    const char *labels[] = {
        s_status.busy ? UI_MSG("取消下载") :
            s_status.state == STANDARD_FONT_IDLE && s_file == STANDARD_FONT_MISSING ? UI_MSG("稍后") : UI_MSG("关闭"),
        dictionary_offer() ? UI_MSG("选择词典") :
            standard_font_wifi_ready() ? UI_MSG("下载并安装") : UI_MSG("连接 WiFi"),
    };
    ui_nav_draw_action_row(fb,labels,action_count());
}

static bool tapped(EpdRect r, const ui_gesture_event_t *ev) {
    return ui_rect_hit(r,ev->x0,ev->y0) && ui_rect_hit(r,ev->x,ev->y);
}

app_redraw_t ui_standard_font_gesture(app_ctx_t *ctx, const ui_gesture_event_t *ev) {
    if (ev->type != UI_GESTURE_TAP) return APP_REDRAW_NONE;
    if (s_owner == STANDARD_INPUT_SETTINGS) {
        if (s_input_wifi.phase == DOWNLOAD_WIFI_PROMPT) {
            ui_download_wifi_action_t action = ui_download_wifi_prompt_tap(ev);
            if (action == DOWNLOAD_WIFI_CANCEL) return ui_standard_font_back();
            if (action == DOWNLOAD_WIFI_SETTINGS) {
                ui_download_wifi_cancel(&s_input_wifi);
                goto open_wifi_settings;
            }
            return APP_REDRAW_NONE;
        }
        if (ui_nav_subpage_close_hit(ev)) return ui_standard_font_back();
        if (!tapped(input_action,ev)) {
            if (s_status.busy || ui_input_dictionary_wifi_pending()) return APP_REDRAW_NONE;
            for (int i = 0; i < 2; ++i) {
                if (!tapped(input_options[i],ev)) continue;
                if (app_settings_set_input_suggestions(i,!app_settings_input_suggestions(i)) != ESP_OK)
                    ui_nav_notice_show(UI_MSG("保存失败，请重试"),ctx->now_ms);
                return APP_REDRAW_PAGE;
            }
            return APP_REDRAW_NONE;
        }
        if (s_status.busy || ui_input_dictionary_wifi_pending()) return ui_standard_font_back();
        if (!input_action_enabled()) return APP_REDRAW_NONE;
        s_input_requested = can_download();
        if (ui_download_wifi_begin(&s_input_wifi)) {
            if (s_input_requested && s_online_version[0]) {
                start_download();
                s_input_requested = false;
            } else check_input_version();
        }
        return APP_REDRAW_PAGE;
    } else {
        int count = action_count();
        if (tapped(ui_nav_action_button(0,count),ev)) return ui_standard_font_back();
        if (count != 2 || !tapped(ui_nav_action_button(1,count),ev)) return APP_REDRAW_NONE;
    }
    if (dictionary_offer()) {
        dismiss();
        ui_dictionary_catalog_open();
        ui_nav_request(ctx,3);
        return APP_REDRAW_NONE;
    }
    if (standard_font_wifi_ready()) {
        start_download();
        return APP_REDRAW_PAGE;
    }
open_wifi_settings:
    s_waiting_wifi = true;
    app_transfer_request_standard_font_wifi();
    ctx->request_app = &app_transfer;
    return APP_REDRAW_NONE;
}
