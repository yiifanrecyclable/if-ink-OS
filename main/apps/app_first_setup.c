/* SPDX-License-Identifier: Apache-2.0 */
#include "app_first_setup.h"

#include "app_font_context.h"
#include "app_registry.h"
#include "app_transfer_mode.h"
#include "assets/firmware_logo.h"
#include "display.h"
#include "read_pico_transfer.h"
#include "settings.h"
#include "standard_font_install.h"
#include "ui_bitmap.h"
#include "ui_download_wifi.h"
#include "ui_gesture.h"
#include "ui_kit.h"
#include "ui_nav.h"

extern const app_desc_t app_transfer;

typedef enum { WELCOME, LANGUAGE, WIFI, RESOURCES, SAVE_ERROR } setup_page_t;
typedef enum { NO_JOB, FONT, CHECK_INPUT, INPUT } setup_job_t;
static setup_page_t s_page;
static setup_job_t s_job;
static int64_t s_welcome_until, s_welcome_retry_at;
static unsigned s_welcome_redraws;
static unsigned s_percent;
static bool s_skip_requested, s_download_failed, s_save_failed, s_wifi_attempt_failed;
static standard_font_file_t s_font, s_input;
static ui_download_wifi_t s_wifi;
static const EpdRect primary = {36,924,612,80};
static const EpdRect secondary = {36,1032,612,80};
static const EpdRect language_buttons[] = {{36,651,294,80},{354,651,294,80}};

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
    app_transfer_request_first_setup_wifi();
    ctx->request_app = &app_transfer;
}

void app_first_setup_skip_wifi(void) { s_skip_requested = true; }

static app_redraw_t finish(app_ctx_t *ctx) {
    ui_download_wifi_cancel(&s_wifi);
    if (app_settings_set_first_setup(FIRST_SETUP_DONE) != ESP_OK) {
        s_page = SAVE_ERROR;
        return APP_REDRAW_PAGE;
    }
    ctx->request_app = app_home_page();
    return APP_REDRAW_NONE;
}

static void on_enter(app_ctx_t *ctx) {
    (void)ctx;
    s_job = NO_JOB;
    s_welcome_until = 0;
    s_welcome_retry_at = 0;
    s_welcome_redraws = 0;
    s_download_failed = s_save_failed = s_wifi_attempt_failed = false;
    s_percent = 0;
    s_page = app_settings_first_setup() == FIRST_SETUP_WELCOME ? WELCOME :
             standard_font_wifi_ready() ? RESOURCES : WIFI;
    files_changed();
    if (s_page == WIFI) {
        char ssid[33];
        bool saved = false;
        if (read_pico_transfer_get_saved_wifi(ssid,&saved) == ESP_OK && saved)
            (void)ui_download_wifi_begin(&s_wifi);
    }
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
    const EpdRect logo = {(UI_LOCK_WIDTH-FIRMWARE_LOGO_SIZE)/2,282,FIRMWARE_LOGO_SIZE,FIRMWARE_LOGO_SIZE};
    ui_bitmap_draw(fb,logo,firmware_logo);
    centered(fb,520,UI_TEXT_TITLE,"if-ink OS");
    if (s_page == WELCOME) {
        centered(fb,691,UI_TEXT_BODY,UI_MSG("欢迎使用"));
        return;
    }
    centered(fb,610,UI_TEXT_BODY,"语言 / Language");
    ui_draw_button(fb,language_buttons[0],"简体中文",false);
    ui_draw_button(fb,language_buttons[1],"English",false);
    if (s_save_failed) {
        centered(fb,817,UI_TEXT_CAPTION,UI_MSG("设置未保存，请重试"));
        ui_draw_button(fb,secondary,UI_MSG("进入首页"),false);
    }
}

static void render(app_ctx_t *ctx, uint8_t *fb) {
    (void)ctx;
    ui_clear_page(fb);
    ui_nav_status(fb);
    if (s_page <= LANGUAGE) { draw_welcome(fb); return; }
    if (s_page == SAVE_ERROR) {
        centered(fb,430,UI_TEXT_TITLE,UI_MSG("设置未保存，请重试"));
        ui_draw_button(fb,primary,UI_MSG("重试"),false);
        ui_draw_button(fb,secondary,UI_MSG("进入首页"),false);
        return;
    }
    if (s_page == WIFI) {
        centered(fb,315,UI_TEXT_TITLE,UI_MSG("连接 WiFi"));
        centered(fb,430,UI_TEXT_BODY,chinese() ? UI_MSG("联网后可下载标准字库和拼音词库") :
                                                UI_MSG("联网后可下载标准字库"));
        if (s_wifi.phase != DOWNLOAD_WIFI_IDLE)
            centered(fb,555,UI_TEXT_CAPTION,UI_MSG("正在连接已保存的 WiFi…"));
        else if (s_wifi_attempt_failed)
            centered(fb,555,UI_TEXT_CAPTION,UI_MSG("没有可用的 WiFi"));
        ui_draw_button(fb,primary,UI_MSG("连接 WiFi"),false);
        ui_draw_button(fb,secondary,UI_MSG("跳过，进入首页"),false);
        return;
    }
    centered(fb,200,UI_TEXT_TITLE,UI_MSG("下载阅读资源"));
    resource_row(fb,360,UI_MSG("标准字库"),s_font,s_job == FONT,standard_font_size());
    if (chinese())
        resource_row(fb,550,UI_MSG("拼音词库"),s_input,s_job == CHECK_INPUT || s_job == INPUT,
                     input_dictionary_online_size());
    if (s_download_failed)
        centered(fb,795,UI_TEXT_CAPTION,UI_MSG("下载未完成，可重试或稍后安装"));
    if (s_job != NO_JOB) {
        ui_draw_button(fb,secondary,UI_MSG("跳过，进入首页"),false);
    } else if (downloadable()) {
        ui_draw_button(fb,primary,s_download_failed ? UI_MSG("重试") : UI_MSG("开始下载"),false);
        ui_draw_button(fb,secondary,UI_MSG("跳过，进入首页"),false);
    } else {
        ui_draw_button(fb,secondary,UI_MSG("进入首页"),false);
    }
}

static EpdRect area_hint(app_ctx_t *ctx) {
    (void)ctx;
    return s_page == LANGUAGE ? (EpdRect){30,568,624,202} : (EpdRect){36,320,612,320};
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

static app_redraw_t on_tick(app_ctx_t *ctx) {
    if (ctx->pressed || ctx->released || (ctx->touch && ctx->touch->touched))
        return APP_REDRAW_NONE;
    if (s_page == WELCOME) {
        if (display_resume_clean_pending() && s_welcome_redraws < 2) {
            if (ctx->now_ms < s_welcome_retry_at) return APP_REDRAW_NONE;
            ++s_welcome_redraws;
            s_welcome_retry_at = ctx->now_ms + 250;
            return APP_REDRAW_FULL;
        }
        if (!s_welcome_until) s_welcome_until = ctx->now_ms + 2000;
        if (ctx->now_ms >= s_welcome_until) {
            s_page = LANGUAGE;
            epd_fill_rect(area_hint(ctx),UI_GRAY_WHITE,ctx->fb);
            draw_welcome(ctx->fb);
            return APP_REDRAW_AREA;
        }
    }
    if (s_job == NO_JOB) {
        if (s_skip_requested) {
            s_skip_requested = false;
            return finish(ctx);
        }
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
        resource_row(ctx->fb,360,UI_MSG("标准字库"),s_font,s_job == FONT,standard_font_size());
        if (chinese())
            resource_row(ctx->fb,550,UI_MSG("拼音词库"),s_input,s_job != FONT,input_dictionary_online_size());
        return APP_REDRAW_AREA;
    }
    if (s_skip_requested) {
        s_skip_requested = false;
        s_job = NO_JOB;
        return finish(ctx);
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

static app_redraw_t skip(app_ctx_t *ctx) {
    if (s_job != NO_JOB) {
        s_skip_requested = true;
        standard_font_cancel();
        return APP_REDRAW_NONE;
    }
    return finish(ctx);
}

static app_redraw_t on_gesture(app_ctx_t *ctx, const ui_gesture_event_t *ev) {
    if (ev->type != UI_GESTURE_TAP) return APP_REDRAW_NONE;
    if (s_page == LANGUAGE) {
        for (int i = 0; i < 2; ++i) {
            if (!tapped(language_buttons[i],ev)) continue;
            s_save_failed = app_settings_set_language((app_language_t)i) != ESP_OK ||
                            app_settings_set_first_setup(FIRST_SETUP_NETWORK) != ESP_OK;
            if (!s_save_failed) {
                s_page = standard_font_wifi_ready() ? RESOURCES : WIFI;
                app_font_activate_system();
                files_changed();
            }
            return APP_REDRAW_PAGE;
        }
        if (!s_save_failed) return APP_REDRAW_NONE;
    }
    if (s_page == WELCOME) return APP_REDRAW_NONE;
    if (tapped(secondary,ev)) {
        if (s_page == SAVE_ERROR || s_page == LANGUAGE) {
            ctx->request_app = app_home_page();
            return APP_REDRAW_NONE;
        }
        return skip(ctx);
    }
    if (!tapped(primary,ev)) return APP_REDRAW_NONE;
    if (s_page == SAVE_ERROR) return finish(ctx);
    if (s_page == WIFI || (s_page == RESOURCES && s_job == NO_JOB && downloadable() && !standard_font_wifi_ready())) {
        open_wifi(ctx);
        return APP_REDRAW_NONE;
    }
    if (s_page == RESOURCES && s_job == NO_JOB && downloadable()) {
        s_download_failed = false;
        start_resources();
        return APP_REDRAW_PAGE;
    }
    return APP_REDRAW_NONE;
}

static app_redraw_t on_key(app_ctx_t *ctx, int key) {
    (void)ctx;
    (void)key;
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
    return s_page == WELCOME || s_job != NO_JOB || s_wifi.phase != DOWNLOAD_WIFI_IDLE;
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
