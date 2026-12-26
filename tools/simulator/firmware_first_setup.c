/* SPDX-License-Identifier: Apache-2.0 */
#include <stdbool.h>
#include <string.h>
#include "esp_app_desc.h"
#include "ui_prepare_splash.h"

bool display_resume_clean_pending(void);
#include "../../main/apps/app_first_setup.c"
extern const app_desc_t simulator_descriptor_transfer;
static const app_desc_t *s_demo_app;
static bool s_demo_show_start;
static int64_t s_demo_prepare_until;

static void demo_route(app_ctx_t *ctx) {
    const app_desc_t *next = NULL;
    if (ctx->request_app == &app_transfer) next = &simulator_descriptor_transfer;
    else if (ctx->request_return && s_demo_app == &simulator_descriptor_transfer)
        next = &app_first_setup;
    else if (ctx->request_app == app_home_page()) next = ctx->request_app;
    if (!next) return;

    ctx->request_app = NULL;
    ctx->request_return = false;
    if (next == app_home_page() && app_settings_first_setup() == FIRST_SETUP_DONE) {
        s_demo_prepare_until = ctx->now_ms + UI_PREPARE_SPLASH_MIN_MS;
        return;
    }
    if (s_demo_app->on_exit) s_demo_app->on_exit(ctx);
    s_demo_app = next;
    app_font_activate_system();
    if (next != app_home_page() && next->on_enter) next->on_enter(ctx);
}

static app_redraw_t replay_tick(app_ctx_t *ctx) {
    if (!s_demo_app) return on_tick(ctx);
    if (s_demo_prepare_until) {
        if (ctx->now_ms >= s_demo_prepare_until) {
            s_demo_prepare_until = 0;
            s_demo_app = app_home_page();
            app_font_activate_system();
        }
        return APP_REDRAW_NONE;
    }
    demo_route(ctx);
    if (s_demo_prepare_until) return APP_REDRAW_NONE;
    if (s_demo_app == app_home_page()) return APP_REDRAW_NONE;
    if (s_demo_show_start) {
        s_demo_show_start = false;
        return APP_REDRAW_NONE;
    }
    app_redraw_t redraw = s_demo_app->on_tick(ctx);
    demo_route(ctx);
    return redraw;
}

#define SIM_REPLAY_TICK replay_tick
#include "replay.h"

extern int simulator_route;

bool display_resume_clean_pending(void) { return false; }

int simulator_first_setup(uint8_t *fb, const char *events) {
    if (!app_settings_first_setup_pending()) return -1;
    app_ctx_t ctx = {.fb=fb,.now_ms=1000};
    on_enter(&ctx);
    on_tick(&ctx);
    simulator_replay(&ctx,on_gesture,on_key,events);
    render(&ctx,fb);
    simulator_route = ctx.request_app == &app_transfer ? 5 : app_index_of(ctx.request_app);
    return s_page;
}


static app_redraw_t demo_gesture(app_ctx_t *ctx, const ui_gesture_event_t *event) {
    if (s_demo_prepare_until || s_demo_app == app_home_page()) return APP_REDRAW_NONE;
    setup_job_t before = s_job;
    app_redraw_t redraw = s_demo_app->on_gesture(ctx,event);
    s_demo_show_start = before == NO_JOB && s_job != NO_JOB;
    return redraw;
}

static app_redraw_t demo_key(app_ctx_t *ctx, int key) {
    return s_demo_prepare_until || s_demo_app == app_home_page() ? APP_REDRAW_NONE : s_demo_app->on_key(ctx,key);
}

int simulator_first_setup_demo(uint8_t *fb, const char *events) {
    s_demo_app = &app_first_setup;
    app_ctx_t ctx = {.fb=fb,.now_ms=1000};
    on_enter(&ctx);
    replay_tick(&ctx);
    simulator_replay(&ctx,demo_gesture,demo_key,events);
    if (s_demo_app == app_home_page()) return -1;
    if (s_demo_prepare_until) ui_prepare_splash_draw(fb, esp_app_get_description()->version);
    else s_demo_app->render(&ctx,fb);
    return s_page;
}

bool simulator_first_setup_demo_wifi(void) {
    return s_demo_app == &simulator_descriptor_transfer;
}

bool simulator_first_setup_demo_preparing(void) {
    return s_demo_prepare_until != 0;
}

bool simulator_first_setup_demo_tick(void) {
    return simulator_first_setup_demo_preparing() ||
           (s_demo_app == &app_first_setup && ((s_page == WELCOME && s_welcome_until >= 0) ||
                                              s_job != NO_JOB));
}
