/* SPDX-License-Identifier: Apache-2.0 */
#include "ui_time_zone.h"

#include <string.h>

const char *ui_time_zone_region_name(app_time_zone_region_t region) {
    static const char *const labels[APP_ZONE_REGION_COUNT] = {
        [APP_ZONE_ASIA] = UI_MSG("亚洲"),
        [APP_ZONE_EUROPE] = UI_MSG("欧洲"),
        [APP_ZONE_AFRICA] = UI_MSG("非洲"),
        [APP_ZONE_NORTH_AMERICA] = UI_MSG("北美洲"),
        [APP_ZONE_SOUTH_AMERICA] = UI_MSG("南美洲"),
        [APP_ZONE_OCEANIA] = UI_MSG("大洋洲"),
    };
    return (unsigned)region < APP_ZONE_REGION_COUNT ? labels[region] : "";
}

void ui_time_zone_label(app_time_zone_t zone, time_t utc, char *label, size_t size) {
    char offset[16];
    app_zone_format_offset(app_zone_offset(zone, utc), offset, sizeof(offset));
    const char *city = app_zone_city_name(zone, ui_i18n_english());
    if (city) ui_snprintf(label, size, "%s · %s", city, offset);
    else strlcpy(label, offset, size);
}

void ui_time_zone_draw_link(uint8_t *fb, EpdRect rect, const char *label) {
    const int center = rect.y + rect.height / 2;
    ui_text_vc(fb, rect.x + 18, center, UI_TEXT_BODY, label, EPD_DRAW_ALIGN_LEFT, false);
    ui_draw_icon(fb, rect.x + rect.width - 21, center, 22, UI_ICON_CHEVRON_RIGHT, UI_GRAY_BLACK);
    ui_hairline(fb, rect.y + rect.height, rect.x, rect.width, UI_GRAY_ITEM_LINE);
}

void ui_time_zone_draw_city(uint8_t *fb, EpdRect rect, app_time_zone_t zone,
                            app_time_zone_t selected, time_t now) {
    const int center = rect.y + rect.height / 2;
    const char *name = app_zone_city_name(zone, ui_i18n_english());
    if (!name) return;
    char offset[16];
    app_zone_format_offset(app_zone_offset(zone, now), offset, sizeof(offset));
    int px = ui_text_fit_px(UI_TEXT_BODY, name, rect.width - 237, rect.height - 12);
    ui_text_fixed_vc(fb, rect.x + 18, center, px, name, EPD_DRAW_ALIGN_LEFT, false);
    ui_text_vc(fb, rect.x + rect.width - 59, center, UI_TEXT_CAPTION, offset, EPD_DRAW_ALIGN_RIGHT, false);
    if (zone == selected) epd_fill_circle(rect.x + rect.width - 24, center, 6, UI_GRAY_BLACK, fb);
    ui_hairline(fb, rect.y + rect.height, rect.x, rect.width, UI_GRAY_ITEM_LINE);
}
