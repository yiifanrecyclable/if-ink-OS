/* SPDX-License-Identifier: Apache-2.0 */
#include "ui_prepare_splash.h"

#include "assets/firmware_logo.h"
#include "ui_bitmap.h"
#include "ui_font.h"
#include "ui_kit.h"

static void splash_text(uint8_t *fb, int y, int px, const char *text) {
    int above, below;
    ui_font_measure_line_px(px, text, &above, &below);
    ui_font_draw_text_px(fb, UI_LOCK_WIDTH/2, y+(above-below)/2, px, text,
                         EPD_DRAW_ALIGN_CENTER, UI_INK_BLACK, UI_INK_WHITE, false);
}

void ui_prepare_splash_draw(uint8_t *fb, const char *version) {
    ui_clear_page(fb);
    const EpdRect logo = {(UI_LOCK_WIDTH-FIRMWARE_LOGO_SIZE)/2, 282,
                          FIRMWARE_LOGO_SIZE, FIRMWARE_LOGO_SIZE};
    ui_bitmap_draw(fb, logo, firmware_logo);
    splash_text(fb, 493, 48, "if-ink OS");
    splash_text(fb, 546, 32, version);
    splash_text(fb, 675, 40, "海内存知己，天涯若比邻");
    splash_text(fb, 806, 32, ui_message(UI_MSG("系统正在准备")));
}
