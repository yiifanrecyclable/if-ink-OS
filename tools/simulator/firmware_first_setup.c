/* SPDX-License-Identifier: Apache-2.0 */
#include <stdbool.h>
#include <string.h>

bool display_resume_clean_pending(void);
#include "../../main/apps/app_first_setup.c"
#define SIM_REPLAY_TICK on_tick
#include "replay.h"

extern int simulator_route;

bool display_resume_clean_pending(void) { return false; }

int simulator_first_setup(uint8_t *fb, const char *events) {
    if (app_settings_first_setup() != FIRST_SETUP_WELCOME &&
        app_settings_first_setup() != FIRST_SETUP_NETWORK)
        return -1;
    app_ctx_t ctx = {.fb=fb,.now_ms=1000};
    on_enter(&ctx);
    on_tick(&ctx);
    simulator_replay(&ctx,on_gesture,on_key,events);
    render(&ctx,fb);
    simulator_route = ctx.request_app == &app_transfer ? 5 : app_index_of(ctx.request_app);
    return s_page;
}
