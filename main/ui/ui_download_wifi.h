/* SPDX-License-Identifier: Apache-2.0 */
#pragma once
#include "app.h"
#include "ui_gesture.h"

typedef enum {
    DOWNLOAD_WIFI_IDLE, DOWNLOAD_WIFI_START, DOWNLOAD_WIFI_WAIT, DOWNLOAD_WIFI_PROMPT,
} ui_download_wifi_phase_t;

typedef struct {
    ui_download_wifi_phase_t phase;
    int64_t deadline_ms;
    bool owns_connection;
} ui_download_wifi_t;

typedef enum {
    DOWNLOAD_WIFI_NO_ACTION, DOWNLOAD_WIFI_CANCEL, DOWNLOAD_WIFI_SETTINGS,
} ui_download_wifi_action_t;

// Return true when the caller can start the download immediately or after a tick.
bool ui_download_wifi_begin(ui_download_wifi_t *attempt);
bool ui_download_wifi_tick(ui_download_wifi_t *attempt, int64_t now_ms);
void ui_download_wifi_cancel(ui_download_wifi_t *attempt);
void ui_download_wifi_draw(const ui_download_wifi_t *attempt, uint8_t *fb);
ui_download_wifi_action_t ui_download_wifi_prompt_tap(const ui_gesture_event_t *event);
