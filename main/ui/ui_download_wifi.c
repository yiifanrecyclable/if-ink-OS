/* SPDX-License-Identifier: Apache-2.0 */
#include "ui_download_wifi.h"
#include "read_pico_transfer.h"
#include "standard_font_install.h"
#include "ui_kit.h"
#include "ui_nav.h"

bool ui_download_wifi_begin(ui_download_wifi_t *attempt) {
    if (standard_font_wifi_ready()) return true;
    attempt->phase = DOWNLOAD_WIFI_START;
    return false;
}

void ui_download_wifi_cancel(ui_download_wifi_t *attempt) {
    if (attempt->owns_connection) (void)read_pico_transfer_try_stop_if_idle();
    *attempt = (ui_download_wifi_t){0};
}

static bool unavailable(ui_download_wifi_t *attempt) {
    ui_download_wifi_cancel(attempt);
    attempt->phase = DOWNLOAD_WIFI_PROMPT;
    return false;
}

bool ui_download_wifi_tick(ui_download_wifi_t *attempt, int64_t now_ms) {
    if (attempt->phase != DOWNLOAD_WIFI_START && attempt->phase != DOWNLOAD_WIFI_WAIT) return false;

    read_pico_transfer_status_t status;
    read_pico_transfer_get_status(&status);
    if (status.mode == READ_PICO_TRANSFER_MODE_STA && status.network_ready) {
        *attempt = (ui_download_wifi_t){0};
        return true;
    }
    if (attempt->phase == DOWNLOAD_WIFI_WAIT) {
        if (status.mode != READ_PICO_TRANSFER_MODE_STA ||
            status.state != READ_PICO_TRANSFER_STARTING || now_ms >= attempt->deadline_ms)
            return unavailable(attempt);
        return false;
    }

    attempt->phase = DOWNLOAD_WIFI_WAIT;
    attempt->deadline_ms = now_ms + 32000;
    if (status.mode == READ_PICO_TRANSFER_MODE_STA && status.state == READ_PICO_TRANSFER_STARTING)
        return false;
    if (status.state != READ_PICO_TRANSFER_STOPPED && status.state != READ_PICO_TRANSFER_ERROR)
        return unavailable(attempt);

    char ssid[33];
    bool saved = false;
    if (read_pico_transfer_get_saved_wifi(ssid,&saved) != ESP_OK || !saved)
        return unavailable(attempt);
    if (status.state == READ_PICO_TRANSFER_ERROR && !read_pico_transfer_try_stop_if_idle())
        return unavailable(attempt);
    const read_pico_transfer_cfg_t config = {.mode=READ_PICO_TRANSFER_MODE_STA,.network_only=true};
    if (read_pico_transfer_start(&config) != ESP_OK) return unavailable(attempt);
    attempt->owns_connection = true;
    return false;
}

void ui_download_wifi_draw(const ui_download_wifi_t *attempt, uint8_t *fb) {
    if (attempt->phase != DOWNLOAD_WIFI_PROMPT) return;
    const ui_action_card_t card = ui_nav_action_card(30);
    ui_nav_draw_action_card(fb,card);
    const char *title = UI_MSG("没有可用的 WiFi");
    ui_text_fixed_vc(fb,36,card.top+44,ui_text_fit_px(UI_TEXT_HEADING,title,612,60),
                     title,EPD_DRAW_ALIGN_LEFT,false);
    const char *message = UI_MSG("请在 WiFi 设置中连接网络后继续下载");
    ui_text_fixed_vc(fb,36,card.top+108,ui_text_fit_px(UI_TEXT_BODY,message,612,52),
                     message,EPD_DRAW_ALIGN_LEFT,false);
    const char *actions[] = {UI_MSG("取消"),UI_MSG("WiFi 设置")};
    ui_nav_draw_action_row(fb,actions,2);
}

ui_download_wifi_action_t ui_download_wifi_prompt_tap(const ui_gesture_event_t *event) {
    if (event->type != UI_GESTURE_TAP) return DOWNLOAD_WIFI_NO_ACTION;
    for (int index = 0; index < 2; ++index) {
        const EpdRect rect = ui_nav_action_button(index,2);
        if (ui_rect_hit(rect,event->x0,event->y0) && ui_rect_hit(rect,event->x,event->y))
            return index ? DOWNLOAD_WIFI_SETTINGS : DOWNLOAD_WIFI_CANCEL;
    }
    const int top = ui_nav_action_card(30).top;
    return event->y0 < top && event->y < top ? DOWNLOAD_WIFI_CANCEL : DOWNLOAD_WIFI_NO_ACTION;
}
