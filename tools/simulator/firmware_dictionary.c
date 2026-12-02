/* SPDX-License-Identifier: Apache-2.0 */
#include "app_registry.h"
#define app_dictionary simulator_descriptor_dictionary
#include "../../main/apps/app_dictionary.c"

#define SIM_REPLAY_RAW(ctx,type,x,y) do { \
    if ((type)=='b') on_media_lost(ctx); \
    if ((type)=='e') on_media_ready(ctx); \
} while (0)
#include "replay.h"

extern int simulator_route;

void simulator_dictionary_app(uint8_t *fb, const char *events) {
    app_ctx_t ctx = {.fb=fb,.now_ms=1000};
    on_enter(&ctx);
    // Match the real loop so result-page geometry is available to the next event.
    render(&ctx,fb);
    for (const char *at=events; at && *at && !ctx.request_app;) {
        char event[80];
        const char *separator = strchr(at,';');
        size_t n = separator ? (size_t)(separator-at) : strlen(at);
        if (n >= sizeof(event)) break;
        memcpy(event,at,n);
        event[n] = 0;
        simulator_replay(&ctx,on_gesture,on_key,event);
        if (!ctx.request_app) { (void)on_tick(&ctx); render(&ctx,fb); }
        at = separator ? separator+1 : NULL;
    }
    if (ctx.request_app) simulator_route = app_index_of(ctx.request_app);
}

int simulator_dictionary_app_value(unsigned item) {
    const int values[] = {s_lookup.editing,s_lookup.state,s_lookup.page,s_lookup.pages};
    return item < sizeof(values)/sizeof(values[0]) ? values[item] : 0;
}

const char *simulator_dictionary_app_text(unsigned item) {
    const char *values[] = {s_lookup.key,s_lookup.name,s_lookup.pronunciation,s_lookup.definition,s_lookup.draft};
    return item < sizeof(values)/sizeof(values[0]) ? values[item] : "";
}
