/* SPDX-License-Identifier: Apache-2.0 */
#include "ui_book_cover.h"

#include "book_cover.h"
#include "ui_kit.h"

int ui_book_cover_radius(EpdRect rect) {
    int radius = BOOK_COVER_RADIUS;
    if (radius > (rect.width - 1) / 2) radius = (rect.width - 1) / 2;
    if (radius > (rect.height - 1) / 2) radius = (rect.height - 1) / 2;
    return radius;
}

static void draw_cover_frame(uint8_t *fb, EpdRect rect, bool clear_corners) {
    if (rect.width <= 0 || rect.height <= 0) return;
    const int radius = ui_book_cover_radius(rect);

    const int left = rect.x, right = rect.x + rect.width - 1;
    const int top = rect.y, bottom = rect.y + rect.height - 1;
    const int horizontal = rect.width - 2 * radius, vertical = rect.height - 2 * radius;
    epd_fill_rect((EpdRect){left + radius, top, horizontal, 1}, UI_GRAY_BLACK, fb);
    epd_fill_rect((EpdRect){left + radius, bottom, horizontal, 1}, UI_GRAY_BLACK, fb);
    epd_fill_rect((EpdRect){left, top + radius, 1, vertical}, UI_GRAY_BLACK, fb);
    epd_fill_rect((EpdRect){right, top + radius, 1, vertical}, UI_GRAY_BLACK, fb);

    const int radius_sq = radius * radius;
    for (int y = 0; y <= radius; ++y) {
        for (int x = 0; x <= radius; ++x) {
            const int dx = radius - x, dy = radius - y;
            uint8_t ink;
            if (dx * dx + dy * dy > radius_sq) {
                if (!clear_corners) continue;
                ink = UI_GRAY_WHITE;
            }
            // 向外一格已离开同一弧面时描黑，使相邻行的边线相接。
            // Trace inside the same mask, overlapping neighboring rows along the staircase.
            else if ((dx + 1) * (dx + 1) + (dy + 1) * (dy + 1) > radius_sq) ink = UI_GRAY_BLACK;
            else continue;

            epd_draw_pixel(left + x, top + y, ink, fb);
            epd_draw_pixel(right - x, top + y, ink, fb);
            epd_draw_pixel(left + x, bottom - y, ink, fb);
            epd_draw_pixel(right - x, bottom - y, ink, fb);
        }
    }
}

void ui_book_cover_frame(uint8_t *fb, EpdRect rect) {
    draw_cover_frame(fb, rect, true);
}

void ui_book_cover_outline(uint8_t *fb, EpdRect rect) {
    draw_cover_frame(fb, rect, false);
}
