/* SPDX-License-Identifier: Apache-2.0 */
#pragma once

#include <string.h>
#include "offline_dictionary.h"
#include "ui_font.h"
#include "ui_kit.h"

// 先按完整拼音分组换行，再用同一个布局绘制。/ Wrap whole reading groups and use the same layout for paint.
static inline int dictionary_pronunciation_layout(uint8_t *fb, EpdRect area, const char *reading, int px) {
    if (!*reading) return 0;
    const int step = px + 14;
    int height = 0;
    const char *end = reading + strlen(reading);
    for (const char *start = reading; start < end;) {
        char line[DICTIONARY_PRONUNCIATION_MAX];
        const char *last_fit = NULL, *cut = start;
        while (cut < end) {
            const char *join = strstr(cut," / ");
            cut = join ? join+2 : end;
            size_t bytes = (size_t)(cut-start);
            memcpy(line,start,bytes);
            line[bytes] = 0;
            if (ui_font_text_width_px(px,line) > area.width) break;
            last_fit = cut;
            if (join) ++cut;
        }
        if (last_fit) cut = last_fit;
        size_t bytes = (size_t)(cut-start);
        memcpy(line,start,bytes);
        line[bytes] = 0;
        if (fb) {
            int fitted = px;
            while (fitted > 16 && ui_font_text_width_px(fitted,line) > area.width) --fitted;
            int above, below;
            ui_font_measure_line_px(fitted,line,&above,&below);
            ui_font_draw_text_px(fb,area.x,area.y+height+(step+above-below)/2,
                                 fitted,line,EPD_DRAW_ALIGN_LEFT,0,15,false);
        }
        height += step;
        start = cut < end ? cut + 1 : end;
    }
    return height;
}
