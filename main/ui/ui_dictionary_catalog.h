/* SPDX-License-Identifier: Apache-2.0 */
#pragma once

#include "app.h"

bool ui_dictionary_catalog_visible(void);
bool ui_dictionary_catalog_wifi_pending(void);
void ui_dictionary_catalog_open(void);
void ui_dictionary_catalog_draw(uint8_t *fb);
EpdRect ui_dictionary_catalog_draw_update(uint8_t *fb);
app_redraw_t ui_dictionary_catalog_tick(app_ctx_t *ctx);
app_redraw_t ui_dictionary_catalog_gesture(app_ctx_t *ctx, const ui_gesture_event_t *ev);
app_redraw_t ui_dictionary_catalog_back(void);
app_redraw_t ui_dictionary_catalog_turn(int direction);
void ui_dictionary_catalog_leave(void);
void ui_dictionary_catalog_interrupt(void);
void ui_dictionary_catalog_media_changed(void);
void ui_dictionary_catalog_wifi_finished(bool returned);
