/* SPDX-License-Identifier: Apache-2.0 */
#include "app_first_setup.h"

#include "app_font_context.h"
#include "app_registry.h"
#include "app_transfer_mode.h"
#include "display.h"
#include "read_pico_transfer.h"
#include "settings.h"
#include "standard_font_install.h"
#include "ui_download_wifi.h"
#include "ui_gesture.h"
#include "ui_kit.h"
#include "ui_menu.h"
#include "ui_nav.h"
#include "ui_prepare_splash.h"
#include "ui_time_zone.h"

extern const app_desc_t app_transfer;

typedef enum {
    WELCOME, LANGUAGE, WIFI, RESOURCES, SAVE_ERROR, TIME_ZONE, TIME_ZONE_REGION, TIME_ZONE_CITY,
    FOLDERS, CLOUD,
} setup_page_t;
typedef enum { NO_JOB, FONT, CHECK_INPUT, INPUT } setup_job_t;
typedef enum { STAY, BACK, FINISH } resource_exit_t;
static setup_page_t s_page;
static setup_job_t s_job;
static resource_exit_t s_resource_exit;
static int64_t s_welcome_until, s_welcome_retry_at;
static unsigned s_welcome_redraws;
static unsigned s_percent;
static bool s_wifi_skipped, s_wifi_back, s_download_failed, s_save_failed, s_wifi_attempt_failed;
static setup_page_t s_wifi_origin;
static standard_font_file_t s_font, s_input;
static ui_download_wifi_t s_wifi;
static const EpdRect primary = {36,976,612,80};
static const EpdRect language_buttons[] = {{36,651,294,80},{354,651,294,80}};
static const EpdRect zone_modify = {36,782,612,80};
static const EpdRect zone_region_button = {36,663,612,60};
enum { ZONE_ROWS = 5, ZONE_PAGER_Y = 1050 };
static app_language_t s_language_draft;
static app_time_zone_t s_zone_draft;
static app_time_zone_region_t s_zone_region;
static unsigned s_zone_page;

static bool chinese(void) { return app_settings_language() == APP_LANGUAGE_ZH; }

static void files_changed(void) {
    s_font = standard_font_file();
    s_input = chinese() ? input_dictionary_file() : STANDARD_FONT_PRESENT;
}

static bool downloadable(void) {
    return s_font == STANDARD_FONT_MISSING || s_input == STANDARD_FONT_MISSING;
}

static void centered(uint8_t *fb, int y, int role, const char *text) {
    int px = ui_text_fit_px(role,text,612,64);
    ui_text_fixed_vc(fb,UI_LOCK_WIDTH/2,y,px,text,EPD_DRAW_ALIGN_CENTER,false);
}

static void open_wifi(app_ctx_t *ctx) {
    ui_download_wifi_cancel(&s_wifi);
    s_wifi_origin = s_page;
    app_transfer_request_first_setup_wifi();
    ctx->request_app = &app_transfer;
}

void app_first_setup_skip_wifi(void) { s_wifi_skipped = true; }
void app_first_setup_back_from_wifi(void) { s_wifi_back = true; }

static app_redraw_t finish(app_ctx_t *ctx) {
    ui_download_wifi_cancel(&s_wifi);
    if (app_settings_set_first_setup(FIRST_SETUP_DONE) != ESP_OK) {
        s_page = SAVE_ERROR;
        return APP_REDRAW_PAGE;
    }
    ctx->request_app = app_home_page();
    return APP_REDRAW_NONE;
}

static void show_network_step(void) {
    s_page = standard_font_wifi_ready() ? RESOURCES : WIFI;
    if (s_page == WIFI) {
        char ssid[33];
        bool saved = false;
        if (read_pico_transfer_get_saved_wifi(ssid,&saved) == ESP_OK && saved)
            (void)ui_download_wifi_begin(&s_wifi);
    }
}

static bool save_step(first_setup_state_t state) {
    s_save_failed = app_settings_set_first_setup(state) != ESP_OK;
    return !s_save_failed;
}

static void on_enter(app_ctx_t *ctx) {
    (void)ctx;
    s_job = NO_JOB;
    s_resource_exit = STAY;
    s_welcome_until = 0;
    s_welcome_retry_at = 0;
    s_welcome_redraws = 0;
    s_download_failed = s_save_failed = s_wifi_attempt_failed = false;
    s_percent = 0;
    files_changed();
    s_language_draft = app_settings_language();
    s_zone_draft = app_settings_time_zone();
    s_zone_region = APP_ZONE_ASIA;
    s_zone_page = 0;
    switch (app_settings_first_setup()) {
    case FIRST_SETUP_WELCOME: s_page = WELCOME; break;
    case FIRST_SETUP_TIME_ZONE: s_page = TIME_ZONE; break;
    case FIRST_SETUP_FOLDERS: s_page = FOLDERS; break;
    case FIRST_SETUP_CLOUD: s_page = CLOUD; break;
    default:
        if (s_wifi_skipped) s_page = RESOURCES;
        else if (s_wifi_back) s_page = s_wifi_origin;
        else show_network_step();
        break;
    }
    s_wifi_skipped = s_wifi_back = false;
}

static void resource_row(uint8_t *fb, int y, const char *label, standard_font_file_t file,
                         bool active, unsigned bytes) {
    ui_text_vc(fb,52,y,UI_TEXT_BODY,label,EPD_DRAW_ALIGN_LEFT,false);
    const char *status = file == STANDARD_FONT_PRESENT ? UI_MSG("已安装") :
                         file == STANDARD_FONT_NO_CARD ? UI_MSG("请插入可写入的 TF 卡") :
                         file == STANDARD_FONT_CONFLICT ? UI_MSG("同名冲突") : UI_MSG("待下载");
    char detail[104];
    if (active && s_job == CHECK_INPUT)
        ui_snprintf(detail,sizeof detail,"%s",UI_MSG("正在检查更新…"));
    else if (active)
        ui_snprintf(detail,sizeof detail,"%u%%",s_percent);
    else if (file == STANDARD_FONT_MISSING && bytes)
        ui_snprintf(detail,sizeof detail,"%s · %.1f MiB",status,bytes / (1024.0 * 1024.0));
    else
        ui_snprintf(detail,sizeof detail,"%s",status);
    ui_text_vc(fb,52,y+52,UI_TEXT_CAPTION,detail,EPD_DRAW_ALIGN_LEFT,false);
    if (active && s_job != CHECK_INPUT) {
        epd_fill_rect((EpdRect){52,y+84,580,6},UI_GRAY_ITEM_LINE,fb);
        if (s_percent) epd_fill_rect((EpdRect){52,y+84,580*(int)s_percent/100,6},UI_GRAY_BLACK,fb);
    }
}

static void draw_welcome(uint8_t *fb) {
    if (s_page == WELCOME) {
        centered(fb,691,UI_TEXT_BODY,UI_MSG("欢迎使用"));
        return;
    }
    centered(fb,610,UI_TEXT_BODY,"语言 / Language");
    ui_draw_button(fb,language_buttons[0],"简体中文",s_language_draft == APP_LANGUAGE_ZH);
    ui_draw_button(fb,language_buttons[1],"English",s_language_draft == APP_LANGUAGE_EN);
    if (s_save_failed) ui_draw_button(fb,primary,UI_MSG("进入首页"),false);
}

static void draw_time_zone_summary(uint8_t *fb) {
    centered(fb,610,UI_TEXT_BODY,UI_MSG("时区"));
    char offset[16], label[96];
    app_zone_format_offset(app_zone_offset(s_zone_draft,time(NULL)),offset,sizeof(offset));
    const char *name = app_zone_city_name(s_zone_draft,ui_i18n_english());
    ui_snprintf(label,sizeof(label),"%s%s%s",name ? name : "",name ? " " : "",offset);
    centered(fb,691,UI_TEXT_TITLE,label);
    ui_draw_button(fb,zone_modify,UI_MSG("修改"),false);
}

static EpdRect setup_zone_city_rect(unsigned row) {
    return (EpdRect){36,724+59*row,612,58};
}

static EpdRect setup_zone_region_rect(unsigned row) {
    return (EpdRect){36,660+65*row,612,64};
}

static unsigned setup_zone_pages(void) {
    return (app_zone_city_count(s_zone_region) + ZONE_ROWS - 1) / ZONE_ROWS;
}

static void draw_time_zone(uint8_t *fb) {
    if (s_page == TIME_ZONE_REGION) {
        centered(fb,610,UI_TEXT_TITLE,UI_MSG("选择地区"));
        for (unsigned i = 0; i < APP_ZONE_REGION_COUNT; ++i)
            ui_time_zone_draw_link(fb, setup_zone_region_rect(i), ui_time_zone_region_name(i));
        return;
    }

    centered(fb,593,UI_TEXT_TITLE,UI_MSG("选择时区"));
    time_t now = time(NULL);
    char label[96];
    ui_time_zone_label(s_zone_draft, now, label, sizeof(label));
    centered(fb,642,UI_TEXT_CAPTION,label);
    ui_time_zone_draw_link(fb, zone_region_button, ui_time_zone_region_name(s_zone_region));
    unsigned first = s_zone_page * ZONE_ROWS;
    unsigned count = app_zone_city_count(s_zone_region);
    for (unsigned i = first; i < count && i - first < ZONE_ROWS; ++i)
        ui_time_zone_draw_city(fb, setup_zone_city_rect(i-first), app_zone_city_at(s_zone_region,i),
                               s_zone_draft, now);
    ui_nav_draw_page_arrows(fb, ZONE_PAGER_Y, s_zone_page, setup_zone_pages(),
                           ui_text_effective_px(UI_TEXT_CAPTION));
}

static void draw_folder_guide(uint8_t *fb) {
    const char *const folders[] = {UI_MSG("书籍"), UI_MSG("文档"), UI_MSG("字体"), UI_MSG("图片")};
    const char *const instructions[] = {
        UI_MSG("请将 epub、txt 文档放入 books 文件夹"),
        UI_MSG("将 md 文档放入 markdown 文件夹"),
        UI_MSG("将 ttf 字体文件放入 fonts 文件夹"),
        UI_MSG("将各种图片文件放入 pictures 文件夹"),
    };
    centered(fb,610,UI_TEXT_TITLE,UI_MSG("存储卡文件夹"));
    for (int i = 0; i < 4; ++i) {
        const int x = 36 + (2*i+1)*612/8;
        ui_draw_icon(fb,x,692,62,UI_ICON_FOLDER,UI_GRAY_BLACK);
        int px = ui_text_fit_px(UI_TEXT_BODY,folders[i],145,48);
        ui_text_fixed_vc(fb,x,760,px,folders[i],EPD_DRAW_ALIGN_CENTER,false);
        centered(fb,820+55*i,UI_TEXT_BODY,instructions[i]);
    }
}

static void draw_cloud_guide(uint8_t *fb) {
    centered(fb,634,UI_TEXT_BODY,UI_MSG("我们更推荐您使用内置的网盘服务，"));
    centered(fb,688,UI_TEXT_BODY,UI_MSG("只需简单的设置，"));
    centered(fb,742,UI_TEXT_BODY,UI_MSG("之后所有的拉取系统都将自动为您分类存放"));
    ui_draw_cloud_app_icon(fb,216,880,false);
    ui_draw_cloud_app_icon(fb,468,880,true);
    ui_text_vc(fb,216,968,UI_TEXT_BODY,UI_MSG("坚果云"),EPD_DRAW_ALIGN_CENTER,false);
    ui_text_vc(fb,468,968,UI_TEXT_BODY,"OneDrive",EPD_DRAW_ALIGN_CENTER,false);
}

static void draw_resource_rows(uint8_t *fb) {
    resource_row(fb,670,UI_MSG("标准字库"),s_font,s_job == FONT,standard_font_size());
    if (chinese())
        resource_row(fb,806,UI_MSG("拼音词库"),s_input,s_job == CHECK_INPUT || s_job == INPUT,
                     input_dictionary_online_size());
}

static void draw_network_step(uint8_t *fb) {
    if (s_page == SAVE_ERROR) {
        centered(fb,690,UI_TEXT_TITLE,UI_MSG("设置未保存，请重试"));
        ui_draw_button(fb,primary,UI_MSG("进入首页"),false);
    } else if (s_page == WIFI) {
        centered(fb,610,UI_TEXT_TITLE,UI_MSG("连接 WiFi"));
        centered(fb,697,UI_TEXT_BODY,chinese() ? UI_MSG("联网后可下载标准字库和拼音词库") :
                                                UI_MSG("联网后可下载标准字库"));
        if (s_wifi.phase != DOWNLOAD_WIFI_IDLE)
            centered(fb,810,UI_TEXT_CAPTION,UI_MSG("正在连接已保存的 WiFi…"));
        else if (s_wifi_attempt_failed)
            centered(fb,810,UI_TEXT_CAPTION,UI_MSG("没有可用的 WiFi"));
        ui_draw_button(fb,primary,UI_MSG("连接 WiFi"),false);
    } else {
        centered(fb,610,UI_TEXT_TITLE,UI_MSG("下载阅读资源"));
        draw_resource_rows(fb);
        if (s_download_failed)
            centered(fb,936,UI_TEXT_CAPTION,UI_MSG("下载未完成，可重试或稍后安装"));
        if (s_job == NO_JOB && downloadable())
            ui_draw_button(fb,primary,s_download_failed ? UI_MSG("重试") : UI_MSG("开始下载"),false);
    }
}

static void render(app_ctx_t *ctx, uint8_t *fb) {
    (void)ctx;
    ui_clear_page(fb);
    ui_nav_status(fb);
    ui_setup_brand_draw(fb);
    if (s_page <= LANGUAGE) draw_welcome(fb);
    else if (s_page == TIME_ZONE) draw_time_zone_summary(fb);
    else if (s_page == TIME_ZONE_CITY || s_page == TIME_ZONE_REGION) draw_time_zone(fb);
    else if (s_page == FOLDERS) draw_folder_guide(fb);
    else if (s_page == CLOUD) draw_cloud_guide(fb);
    else draw_network_step(fb);
    if (s_save_failed && s_page != SAVE_ERROR)
        centered(fb,s_page == FOLDERS ? 1048 : s_page == CLOUD ? 1034 : 913,
                 UI_TEXT_CAPTION,UI_MSG("设置未保存，请重试"));
    ui_setup_nav_draw(fb,s_page != WELCOME);
}

static EpdRect area_hint(app_ctx_t *ctx) {
    (void)ctx;
    return (EpdRect){36,645,612,261};
}

static void start_resources(void) {
    s_percent = 0;
    if (s_font == STANDARD_FONT_MISSING) {
        s_job = FONT;
        standard_font_start();
    } else if (chinese() && s_input == STANDARD_FONT_MISSING) {
        s_job = CHECK_INPUT;
        input_dictionary_check();
    }
}

static app_redraw_t leave_resources(app_ctx_t *ctx, resource_exit_t destination) {
    if (s_job != NO_JOB) {
        s_resource_exit = destination;
        standard_font_cancel();
        return APP_REDRAW_NONE;
    }
    if (destination == FINISH) return finish(ctx);
    s_page = WIFI;
    return APP_REDRAW_PAGE;
}

static app_redraw_t on_tick(app_ctx_t *ctx) {
    if (ctx->pressed || ctx->released || (ctx->touch && ctx->touch->touched))
        return APP_REDRAW_NONE;
    if (s_page == WELCOME && s_welcome_until >= 0) {
        if (display_resume_clean_pending() && s_welcome_redraws < 2) {
            if (ctx->now_ms < s_welcome_retry_at) return APP_REDRAW_NONE;
            ++s_welcome_redraws;
            s_welcome_retry_at = ctx->now_ms + 250;
            return APP_REDRAW_FULL;
        }
        if (!s_welcome_until) s_welcome_until = ctx->now_ms + 2000;
        if (ctx->now_ms >= s_welcome_until) {
            s_page = LANGUAGE;
            return APP_REDRAW_PAGE;
        }
    }
    if (s_job == NO_JOB) {
        if (s_page != WIFI || s_wifi.phase == DOWNLOAD_WIFI_IDLE) return APP_REDRAW_NONE;
        if (ui_download_wifi_tick(&s_wifi,ctx->now_ms)) {
            s_page = RESOURCES;
            files_changed();
            return APP_REDRAW_PAGE;
        }
        if (s_wifi.phase == DOWNLOAD_WIFI_PROMPT) {
            ui_download_wifi_cancel(&s_wifi);
            s_wifi_attempt_failed = true;
            return APP_REDRAW_PAGE;
        }
        return APP_REDRAW_NONE;
    }
    standard_font_status_t status = s_job == FONT ? standard_font_status() : input_dictionary_status();
    if (status.busy) {
        unsigned percent = status.percent / 5 * 5;
        if (percent == s_percent) return APP_REDRAW_NONE;
        s_percent = percent;
        EpdRect area = area_hint(ctx);
        epd_fill_rect(area,UI_GRAY_WHITE,ctx->fb);
        draw_resource_rows(ctx->fb);
        return APP_REDRAW_AREA;
    }
    if (s_resource_exit != STAY) {
        resource_exit_t destination = s_resource_exit;
        s_resource_exit = STAY;
        s_job = NO_JOB;
        files_changed();
        return leave_resources(ctx,destination);
    }
    if (s_job == CHECK_INPUT && status.state == STANDARD_FONT_CHECKED && input_dictionary_online_size()) {
        s_job = INPUT;
        input_dictionary_start();
        return APP_REDRAW_PAGE;
    }
    setup_job_t completed = s_job;
    s_job = NO_JOB;
    files_changed();
    s_download_failed = status.state != STANDARD_FONT_INSTALLED;
    if (!s_download_failed && completed == FONT) {
        app_font_activate_system();
        start_resources();
    }
    return APP_REDRAW_PAGE;
}

static bool tapped(EpdRect area, const ui_gesture_event_t *ev) {
    return ui_rect_hit(area,ev->x0,ev->y0) && ui_rect_hit(area,ev->x,ev->y);
}

static app_redraw_t setup_zone_turn(int direction) {
    int next = (int)s_zone_page + direction;
    if (next < 0 || (unsigned)next >= setup_zone_pages()) return APP_REDRAW_NONE;
    s_zone_page = (unsigned)next;
    return APP_REDRAW_PAGE;
}

static app_redraw_t setup_zone_back(void) {
    s_save_failed = false;
    if (s_page == TIME_ZONE_REGION) s_page = TIME_ZONE_CITY;
    else if (s_page == TIME_ZONE_CITY) s_page = TIME_ZONE;
    else if (save_step(FIRST_SETUP_WELCOME)) s_page = LANGUAGE;
    return APP_REDRAW_PAGE;
}

static app_redraw_t setup_zone_gesture(const ui_gesture_event_t *ev) {
    if (s_page == TIME_ZONE) {
        if (tapped(zone_modify,ev)) {
            s_save_failed = false;
            s_page = TIME_ZONE_CITY;
        } else return APP_REDRAW_NONE;
        return APP_REDRAW_PAGE;
    }
    if (s_page == TIME_ZONE_REGION) {
        for (unsigned i = 0; i < APP_ZONE_REGION_COUNT; ++i) {
            if (!tapped(setup_zone_region_rect(i),ev)) continue;
            if (s_zone_region != (app_time_zone_region_t)i) {
                s_zone_region = (app_time_zone_region_t)i;
                s_zone_page = 0;
            }
            s_page = TIME_ZONE_CITY;
            return APP_REDRAW_PAGE;
        }
        return APP_REDRAW_NONE;
    }
    if (tapped(zone_region_button,ev)) {
        s_page = TIME_ZONE_REGION;
        return APP_REDRAW_PAGE;
    }
    for (int direction = -1; direction <= 1; direction += 2)
        if (tapped(ui_nav_page_arrow_rect(direction,ZONE_PAGER_Y),ev))
            return setup_zone_turn(direction);
    unsigned first = s_zone_page * ZONE_ROWS;
    unsigned count = app_zone_city_count(s_zone_region);
    for (unsigned i = first; i < count && i - first < ZONE_ROWS; ++i) {
        if (!tapped(setup_zone_city_rect(i-first),ev)) continue;
        s_zone_draft = app_zone_city_at(s_zone_region,i);
        s_page = TIME_ZONE;
        return APP_REDRAW_PAGE;
    }
    return APP_REDRAW_NONE;
}

static app_redraw_t previous_page(app_ctx_t *ctx) {
    switch (s_page) {
    case WELCOME: return APP_REDRAW_NONE;
    case LANGUAGE:
        s_save_failed = false;
        s_welcome_until = -1;
        s_page = WELCOME;
        break;
    case TIME_ZONE:
    case TIME_ZONE_CITY:
    case TIME_ZONE_REGION: return setup_zone_back();
    case FOLDERS:
        if (save_step(FIRST_SETUP_TIME_ZONE)) s_page = TIME_ZONE;
        break;
    case CLOUD:
        if (save_step(FIRST_SETUP_FOLDERS)) s_page = FOLDERS;
        break;
    case WIFI:
        if (save_step(FIRST_SETUP_CLOUD)) {
            ui_download_wifi_cancel(&s_wifi);
            s_page = CLOUD;
        }
        break;
    case RESOURCES: return leave_resources(ctx,BACK);
    case SAVE_ERROR: s_page = RESOURCES; break;
    }
    return APP_REDRAW_PAGE;
}

static app_redraw_t next_page(app_ctx_t *ctx) {
    switch (s_page) {
    case WELCOME: s_page = LANGUAGE; break;
    case LANGUAGE:
        s_save_failed = app_settings_set_language(s_language_draft) != ESP_OK;
        if (s_save_failed) (void)app_settings_take_save_error();
        else if (save_step(FIRST_SETUP_TIME_ZONE)) {
            s_page = TIME_ZONE;
            app_font_activate_system();
            files_changed();
        }
        break;
    case TIME_ZONE:
        s_save_failed = app_settings_set_time_zone(s_zone_draft) != ESP_OK;
        if (s_save_failed) (void)app_settings_take_save_error();
        else if (save_step(FIRST_SETUP_FOLDERS)) s_page = FOLDERS;
        break;
    case TIME_ZONE_REGION: s_page = TIME_ZONE_CITY; break;
    case TIME_ZONE_CITY: s_page = TIME_ZONE; break;
    case FOLDERS:
        if (save_step(FIRST_SETUP_CLOUD)) s_page = CLOUD;
        break;
    case CLOUD:
        if (save_step(FIRST_SETUP_NETWORK)) show_network_step();
        break;
    case WIFI:
        ui_download_wifi_cancel(&s_wifi);
        files_changed();
        s_page = RESOURCES;
        break;
    case RESOURCES: return leave_resources(ctx,FINISH);
    case SAVE_ERROR: return finish(ctx);
    }
    return APP_REDRAW_PAGE;
}

static app_redraw_t on_gesture(app_ctx_t *ctx, const ui_gesture_event_t *ev) {
    if (ev->type != UI_GESTURE_TAP || s_resource_exit != STAY) return APP_REDRAW_NONE;
    if (tapped(ui_setup_nav_rect(false),ev)) return previous_page(ctx);
    if (tapped(ui_setup_nav_rect(true),ev)) return next_page(ctx);
    if (s_page == TIME_ZONE || s_page == TIME_ZONE_CITY || s_page == TIME_ZONE_REGION)
        return setup_zone_gesture(ev);
    if (s_page == LANGUAGE) {
        for (int i = 0; i < 2; ++i) {
            if (!tapped(language_buttons[i],ev)) continue;
            s_language_draft = (app_language_t)i;
            s_save_failed = false;
            return APP_REDRAW_PAGE;
        }
    }
    if (!tapped(primary,ev)) return APP_REDRAW_NONE;
    if (s_page == SAVE_ERROR || (s_page == LANGUAGE && s_save_failed)) {
        ctx->request_app = app_home_page();
    } else if (s_page == WIFI) {
        open_wifi(ctx);
    } else if (s_page == RESOURCES && s_job == NO_JOB && downloadable()) {
        if (!standard_font_wifi_ready()) open_wifi(ctx);
        else {
            s_download_failed = false;
            start_resources();
            return APP_REDRAW_PAGE;
        }
    }
    return APP_REDRAW_NONE;
}

static app_redraw_t on_key(app_ctx_t *ctx, int key) {
    (void)ctx;
    if ((s_page == TIME_ZONE || s_page == TIME_ZONE_CITY || s_page == TIME_ZONE_REGION) &&
        key == UI_KEY_2) return setup_zone_back();
    if (s_page == TIME_ZONE_CITY && (key == UI_KEY_1 || key == UI_KEY_3))
        return setup_zone_turn(key == UI_KEY_1 ? -1 : 1);
    return APP_REDRAW_NONE;
}

static void on_media_changed(app_ctx_t *ctx) {
    (void)ctx;
    if (s_job != NO_JOB) standard_font_stop();
    files_changed();
}

static esp_err_t prepare_sleep(app_ctx_t *ctx) {
    (void)ctx;
    ui_download_wifi_cancel(&s_wifi);
    if (s_job != NO_JOB) standard_font_stop();
    return ESP_OK;
}

static bool prevent_idle_sleep(app_ctx_t *ctx) {
    (void)ctx;
    return (s_page == WELCOME && s_welcome_until >= 0) || s_job != NO_JOB ||
           s_wifi.phase != DOWNLOAD_WIFI_IDLE;
}

static bool menu_handle_enabled(app_ctx_t *ctx) {
    (void)ctx;
    return false;
}

const app_desc_t app_first_setup = {
    .title = UI_MSG("首次设置"), .owns_keys = true, .defer_middle_short = true, .enter_full = true,
    .menu_handle_enabled = menu_handle_enabled,
    .on_enter = on_enter, .render = render, .area_hint = area_hint, .on_gesture = on_gesture, .on_tick = on_tick,
    .on_key = on_key, .on_key_long = on_key, .on_media_lost = on_media_changed, .on_media_ready = on_media_changed,
    .prepare_sleep = prepare_sleep, .prevent_idle_sleep = prevent_idle_sleep,
};
