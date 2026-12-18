/* SPDX-License-Identifier: Apache-2.0 */
#pragma once
#include "standard_font_install.h"
#include "ui_font.h"

enum { DICTIONARY_MARGIN = 24, DICTIONARY_CONTROLS = 56, DICTIONARY_HEADWORD_MIN = 58,
       DICTIONARY_PRONUNCIATION_HEIGHT = 46, DICTIONARY_BOTTOM = 14, DICTIONARY_PAGER = 53,
       RANGE_HEADER_MARGIN = 12, RANGE_LABEL_WIDTH = 5*UI_STATUS_SIGNATURE_PX+12,
       DICTIONARY_SIDE_MIN = 2*RANGE_HEADER_MARGIN+RANGE_LABEL_WIDTH+8*15 };

static int reader_dictionary_headword_height(void) {
    int height = s_px + 12;
    return height < DICTIONARY_HEADWORD_MIN ? DICTIONARY_HEADWORD_MIN : height;
}

static int reader_dictionary_definition_px(void) {
    return s_px*9/10;
}

static int reader_dictionary_line_step(int px) {
    return px * 9 / 8;
}

static int reader_dictionary_minimum_height(void) {
    return DICTIONARY_CONTROLS+reader_dictionary_headword_height()+DICTIONARY_PRONUNCIATION_HEIGHT+
           DICTIONARY_BOTTOM+DICTIONARY_PAGER+reader_dictionary_line_step(reader_dictionary_definition_px());
}

static EpdRect reader_dictionary_bounds(const book_selection_t *selection) {
    EpdRect bounds = selection->rows[0];
    for (unsigned i = 1; i < selection->count; ++i)
        bounds = ui_rect_union(bounds,selection->rows[i]);
    return bounds;
}

static EpdRect reader_dictionary_limit(EpdRect bounds) {
    bool wide = reader_landscape();
    int width = wide ? UI_LOCK_HEIGHT : UI_LOCK_WIDTH;
    int height = wide ? UI_LOCK_WIDTH : UI_LOCK_HEIGHT;
    if (wide) {
        const int gap = 12 + UI_NAV_SHADOW_DEPTH;
        int left = bounds.x - gap, right = width - bounds.x - bounds.width - gap;
        bool at_left = s_dictionary.x >= width / 2;
        if ((at_left ? left : right) < DICTIONARY_SIDE_MIN) at_left = left > right;
        int extent = at_left ? left : right;
        if (extent >= DICTIONARY_SIDE_MIN) {
            if (extent > 540) extent = 540;
            return (EpdRect){at_left ? 0 : width - extent, 0, extent, height};
        }
    }
    int above = bounds.y - 12 - UI_NAV_SHADOW_DEPTH;
    int below = height - bounds.y - bounds.height - 12 - UI_NAV_SHADOW_DEPTH;
    bool at_top = s_dictionary.y >= height / 2;
    int minimum = reader_dictionary_minimum_height();
    if ((at_top ? above : below) < minimum) at_top = above > below;
    int extent = at_top ? above : below;
    int maximum = wide ? 355 : 490;
    if (maximum < minimum) maximum = minimum;
    if (extent > maximum) extent = maximum;
    if (extent < 0) extent = 0;
    return (EpdRect){0,at_top ? 0 : height - extent,width,extent};
}

static void reader_dictionary_shadow(uint8_t *fb, EpdRect card, bool side) {
    for (int distance = 1; distance <= UI_NAV_SHADOW_DEPTH; ++distance) {
        uint8_t gray = (uint8_t)(0xff - (UI_NAV_SHADOW_DEPTH+1-distance)*0x66/UI_NAV_SHADOW_DEPTH);
        EpdRect strip;
        if (side) {
            int x = card.x ? card.x-distance : card.x+card.width-1+distance;
            strip = (EpdRect){x,card.y,1,card.height};
        } else {
            int y = card.y ? card.y-distance : card.y+card.height-1+distance;
            strip = (EpdRect){card.x,y,card.width,1};
        }
        epd_fill_rect(strip,gray,fb);
    }
}

static EpdRect reader_range_arrow_rect(EpdRect card, int side, int step) {
    int width = (card.width-2*RANGE_HEADER_MARGIN-RANGE_LABEL_WIDTH)/8;
    if (width > 48) width = 48;
    const int group = side ? card.width-RANGE_HEADER_MARGIN-4*width : RANGE_HEADER_MARGIN;
    const int index = step < 0 ? step+2 : step+1;
    return (EpdRect){card.x+group+index*width,card.y,width,DICTIONARY_CONTROLS};
}

static void reader_range_draw_arrow(uint8_t *fb, EpdRect rect, int step, bool enabled) {
    const int x = rect.x+rect.width/2, y = rect.y+rect.height/2;
    const int px = rect.width >= 22 ? 27 : rect.width+5;
    const uint8_t ink = enabled ? UI_GRAY_BLACK : 0x99;
    const ui_icon_t icon = step < 0 ? UI_ICON_CHEVRON_LEFT : UI_ICON_CHEVRON_RIGHT;
    if (abs(step) == 2) {
        const int offset = (px+2)/5;
        ui_draw_icon(fb,x-offset,y,px,icon,ink);
        ui_draw_icon(fb,x+offset,y,px,icon,ink);
    } else {
        ui_draw_icon(fb,x,y,px,icon,ink);
    }
}

static EpdRect reader_dictionary_switch_rect(EpdRect card) {
    int width = card.width * 9 / 20;
    if (width < 132) width = 132;
    int maximum = card.width-2*DICTIONARY_MARGIN-8-s_px;
    if (width > maximum) width = maximum;
    return (EpdRect){card.x+card.width-width-DICTIONARY_MARGIN,
                     card.y+DICTIONARY_CONTROLS,width,reader_dictionary_headword_height()};
}

static size_t reader_dictionary_label(const char *name, char label[DICTIONARY_NAME_MAX]) {
    static const size_t split_at[DICTIONARY_PACKAGE_COUNT] = {
        [DICTIONARY_ECDICT] = sizeof("ECDICT")-1,
        [DICTIONARY_CC_CEDICT] = sizeof("CC-CEDICT")-1,
        [DICTIONARY_IF_ZH] = sizeof("IF简明")-1,
        [DICTIONARY_WORDNET] = sizeof("普林斯顿")-1,
    };
    for (int i = 0; i < DICTIONARY_PACKAGE_COUNT; ++i) {
        if (!strcmp(name,dictionary_package_name(i))) {
            snprintf(label,DICTIONARY_NAME_MAX,"%s",dictionary_package_title(i));
            return split_at[i];
        }
    }
    size_t length = strlen(name);
    snprintf(label,DICTIONARY_NAME_MAX,"%.*s",(int)(length > 7 ? length-7 : length),name);
    return 0;
}

static void reader_dictionary_draw_label_line(uint8_t *fb, int x, int y, int width, char *line) {
    int px = 24;
    while (px > 16 && ui_text_fixed_width_px(px,line) > width) --px;
    fit_fixed_text(line,px,width);
    ui_text_fixed_vc(fb,x,y,px,line,EPD_DRAW_ALIGN_RIGHT,false);
}

static EpdRect reader_dictionary_arrow_rect(EpdRect card, int direction) {
    return (EpdRect){card.x+(direction < 0 ? 16 : card.width-91),
                     card.y+card.height-DICTIONARY_PAGER,75,DICTIONARY_PAGER};
}

static void reader_dictionary_tone(uint8_t *row, int start, int end, const uint8_t *fade) {
    if (start >= end) return;
    if (start & 1) {
        uint8_t *byte = row + start / 2;
        *byte = (uint8_t)((*byte & 15) | (fade ? fade[*byte] & 0xf0 : (~*byte) & 0xf0));
        ++start;
    }
    for (; start+1 < end; start+=2) {
        uint8_t *byte = row + start / 2;
        *byte = fade ? fade[*byte] : (uint8_t)~*byte;
    }
    if (start < end) {
        uint8_t *byte = row + start / 2;
        *byte = (uint8_t)((*byte & 0xf0) | (fade ? fade[*byte] & 15 : (~*byte) & 15));
    }
}

static void reader_dictionary_backdrop(uint8_t *fb, const book_selection_t *selection) {
    uint8_t fade[256];
    for (unsigned i = 0; i < 256; ++i)
        fade[i] = (uint8_t)((9+((i>>4)*6+7)/15)*16 + 9+((i&15)*6+7)/15);
    EpdRect selected[BOOK_SELECTION_ROWS];
    unsigned count = selection->count;
    int width = epd_width(), height = epd_height();
    for (unsigned i = 0; i < count; ++i) {
        EpdRect r = ui_rotate_rect_to_fb(selection->rows[i]);
        unsigned pos = i;
        while (pos && selected[pos-1].x > r.x) {
            selected[pos] = selected[pos-1];
            --pos;
        }
        selected[pos] = r;
    }
    for (int y = 0; y < height; ++y) {
        uint8_t *row = fb + (size_t)y*width/2;
        int x = 0;
        for (unsigned i = 0; i < count; ++i) {
            EpdRect r = selected[i];
            if (y < r.y || y >= r.y+r.height) continue;
            int end = r.x+r.width;
            if (end > width) end = width;
            if (end <= x) continue;
            if (r.x > x) {
                reader_dictionary_tone(row,x,r.x,fade);
                x = r.x;
            }
            reader_dictionary_tone(row,x,end,NULL);
            x = end;
        }
        reader_dictionary_tone(row,x,width,fade);
    }
}

#include "dictionary_definition_ui.h"
#include "dictionary_pronunciation_ui.h"

static EpdRect excerpt_dictionary_action(EpdRect card) {
    EpdRect left = reader_range_arrow_rect(card,0,2);
    EpdRect right = reader_range_arrow_rect(card,1,-2);
    int start = left.x+left.width+3;
    int end = right.x-3;
    if (end-start > 260) {
        int pad = (end-start-260)/2;
        start += pad;
        end -= pad;
    }
    return (EpdRect){start,card.y+4,end-start,DICTIONARY_CONTROLS-8};
}

static const char *reader_dictionary_excerpt_label(void) {
    if (!reader_excerpt_allowed() || reader_book_vertical()) return "";
    return reader_excerpt_marked(s_dictionary.hit) ? UI_MSG("编辑摘录") : UI_MSG("摘录整句");
}

static void draw_excerpt_range_label(uint8_t *fb, EpdRect rect, const char *label) {
    const bool restore_reading = app_font_reading_active();
    char face[TTF_FONT_PATH_MAX];
    if (restore_reading) {
        strlcpy(face,ttf_font_path(),sizeof(face));
        app_font_activate_system();
    }
    const int px = UI_STATUS_SIGNATURE_PX;
    const int x = rect.x+rect.width/2, y = rect.y+rect.height/2;
    const char *text = ui_message(label);
    const char *space = strchr(text,' ');
    if (space && ui_text_fixed_width_px(px,text) > rect.width) {
        char first[64];
        snprintf(first,sizeof(first),"%.*s",(int)(space-text),text);
        ui_text_fixed_vc(fb,x,y-px/2,px,first,EPD_DRAW_ALIGN_CENTER,false);
        ui_text_fixed_vc(fb,x,y+px/2,px,space+1,EPD_DRAW_ALIGN_CENTER,false);
    } else {
        ui_text_fixed_vc(fb,x,y,px,text,EPD_DRAW_ALIGN_CENTER,false);
    }
    if (restore_reading) app_font_restore_reading(face);
}

static void draw_reader_dictionary(uint8_t *fb) {
    enum EpdRotation previous = epd_get_rotation();
    if (reader_landscape()) reader_set_landscape_rotation();
    reader_dictionary_backdrop(fb,&s_dictionary.selection);
    char face[TTF_FONT_PATH_MAX];
    copy_text(face,sizeof(face),ttf_font_path());
    EpdRect bounds = reader_dictionary_bounds(&s_dictionary.selection);
    EpdRect limit = reader_dictionary_limit(bounds);
    EpdRect card = limit;
    const bool side = card.width < (reader_landscape() ? UI_LOCK_HEIGHT : UI_LOCK_WIDTH);
    bool found = s_dictionary.result == DICTIONARY_FOUND;
    const char *definition = s_dictionary.definition;
    const char *end = definition + strlen(definition);
    bool english = found && dictionary_definition_english(definition);
    int px = reader_dictionary_definition_px(), step = reader_dictionary_line_step(px);
    int title_bottom = DICTIONARY_CONTROLS + reader_dictionary_headword_height();
    int width = card.width-DICTIONARY_MARGIN*2;
    const int reading_px = 30;
    int pronunciation_height = dictionary_pronunciation_layout(NULL,(EpdRect){0,0,width,0},
                                                               s_dictionary.pronunciation,reading_px);
    int header = title_bottom + pronunciation_height;
    int available = card.height-header-DICTIONARY_BOTTOM;
    if (found) app_font_activate_definition(english);
    int dash = english ? ttf_text_width_px(px,"-") : 0;
    unsigned lines = 0;
    for (const char *at = definition; at < end; ++lines)
        at = dictionary_definition_line(definition,at,end,px,width,english,dash).next;
    if (!lines) lines = 1;
    unsigned per_page = available > 0 ? (unsigned)(available / step) : 1;
    if (lines > per_page && available >= step + DICTIONARY_PAGER)
        per_page = (unsigned)((available - DICTIONARY_PAGER) / step);
    if (!per_page) per_page = 1;
    if (per_page > lines) per_page = lines;
    s_dictionary.pages = (lines+per_page-1)/per_page;
    if (s_dictionary.page >= s_dictionary.pages) s_dictionary.page = s_dictionary.pages-1;
    bool paged = s_dictionary.pages > 1;
    int height = header+(int)per_page*step+DICTIONARY_BOTTOM+(paged ? DICTIONARY_PAGER : 0);
    if (!side && height < card.height) {
        if (limit.y) card.y += limit.height-height;
        card.height = height;
    }
    s_dictionary.card = card;
    reader_dictionary_shadow(fb,card,side);
    epd_fill_rect(card,UI_GRAY_WHITE,fb);
    if (side)
        epd_draw_rect(card,UI_GRAY_SECTION_LINE,fb);
    else
        ui_hairline(fb,card.y ? card.y : card.height-2,card.x,card.width,UI_GRAY_SECTION_LINE);
    ui_hairline(fb,card.y+DICTIONARY_CONTROLS-1,card.x+DICTIONARY_MARGIN,width,UI_GRAY_ITEM_LINE);

    int y = card.y+header+step/2;
    if (found) {
        const char *definition_font=ttf_font_path();
        unsigned weight=strcmp(definition_font,s_font_path) ? content_reader_weight(definition_font) : s_reader_weight;
        int old_stroke=ttf_set_stroke_adjust(reader_weight_stroke(weight));
        const char *at = definition;
        for (unsigned i = 0; i < s_dictionary.page*per_page; ++i)
            at = dictionary_definition_line(definition,at,end,px,width,english,dash).next;
        int text_bottom = card.y+card.height-(paged ? DICTIONARY_PAGER : 0);
        for (unsigned i = 0; i < per_page && at < end && y+step/2 <= text_bottom; ++i, y+=step) {
            dictionary_definition_line_t line = dictionary_definition_line(definition,at,end,px,width,english,dash);
            char text[DICTIONARY_TEXT_MAX + 1];
            size_t length = (size_t)(line.end-line.start);
            memcpy(text,line.start,length);
            if (line.hyphen) text[length++] = '-';
            text[length] = 0;
            int above, below;
            ttf_measure_line_px(px,text,&above,&below);
            int baseline = y+(above-below)/2;
            if (english && line.wrapped)
                ttf_draw_text_px_fitted(fb,card.x+DICTIONARY_MARGIN,baseline,px,text,0,width,true,0,15);
            else
                ttf_draw_text_px(fb,card.x+DICTIONARY_MARGIN,baseline,px,text,EPD_DRAW_ALIGN_LEFT,0,15);
            at = line.next;
        }
        ttf_set_stroke_adjust(old_stroke);
    }

    app_font_activate_system();
    for (int side = 0; side < 2; ++side) {
        for (int step = -2; step <= 2; ++step)
            if (step) reader_range_draw_arrow(fb,reader_range_arrow_rect(card,side,step),step,abs(step)==1);
    }

    EpdRect name_rect = reader_dictionary_switch_rect(card);
    int row_y = name_rect.y+name_rect.height/2;
    char title[DICTIONARY_WORD_MAX];
    size_t title_len = s_dictionary.range.end-s_dictionary.range.start;
    memcpy(title,s_text+s_dictionary.range.start,title_len);
    title[title_len] = 0;
    fit_fixed_text(title,s_px,name_rect.x-card.x-DICTIONARY_MARGIN-8);
    ui_text_fixed_vc(fb,card.x+DICTIONARY_MARGIN,row_y,s_px,title,EPD_DRAW_ALIGN_LEFT,false);

    if (s_dictionary.name[0]) {
        char label[DICTIONARY_NAME_MAX];
        size_t split = reader_dictionary_label(s_dictionary.name,label);
        bool switching = s_dictionary.switch_to[0];
        int arrow_width = switching ? 19 : 0;
        int right = name_rect.x+name_rect.width-arrow_width;
        int width = name_rect.width-arrow_width;
        if (split && ui_text_fixed_width_px(24,label) > width) {
            char first[DICTIONARY_NAME_MAX];
            snprintf(first,sizeof(first),"%.*s",(int)split,label);
            char *second = label+split;
            if (*second == ' ') ++second;
            reader_dictionary_draw_label_line(fb,right,row_y-13,width,first);
            reader_dictionary_draw_label_line(fb,right,row_y+13,width,second);
        } else {
            reader_dictionary_draw_label_line(fb,right,row_y,width,label);
        }
        if (switching) ui_draw_icon(fb,right+11,row_y,16,UI_ICON_CHEVRON_RIGHT,UI_GRAY_BLACK);
    }
    dictionary_pronunciation_layout(fb,(EpdRect){card.x+DICTIONARY_MARGIN,card.y+title_bottom,width,0},
                                    s_dictionary.pronunciation,reading_px);
    if (!found) {
        const char *message = !s_dictionary.name[0] ? UI_MSG("请在设置中安装离线词典") :
            s_dictionary.result == DICTIONARY_INVALID ? UI_MSG("无法读取此词典") : UI_MSG("未找到释义");
        int size = ui_text_fit_px(px,message,width,step);
        ui_text_fixed_vc(fb,card.x+DICTIONARY_MARGIN,y,size,message,EPD_DRAW_ALIGN_LEFT,false);
    }
    if (paged) {
        int top = card.y+card.height-DICTIONARY_PAGER, cy = top+DICTIONARY_PAGER/2;
        ui_hairline(fb,top,card.x+DICTIONARY_MARGIN,width,UI_GRAY_ITEM_LINE);
        for (int direction = -1; direction <= 1; direction += 2) {
            EpdRect arrow = reader_dictionary_arrow_rect(card,direction);
            bool enabled = direction < 0 ? s_dictionary.page > 0 :
                           s_dictionary.page+1 < s_dictionary.pages;
            ui_draw_icon(fb,arrow.x+arrow.width/2,cy,27,
                         direction < 0 ? UI_ICON_CHEVRON_LEFT : UI_ICON_CHEVRON_RIGHT,
                         enabled ? UI_GRAY_BLACK : 0x99);
        }
        char counter[32];
        snprintf(counter,sizeof(counter),"%u / %u",s_dictionary.page+1,s_dictionary.pages);
        ui_text_fixed_vc(fb,card.x+card.width/2,cy,23,counter,EPD_DRAW_ALIGN_CENTER,false);
    }
    const char *excerpt_label = reader_dictionary_excerpt_label();
    if (*excerpt_label) draw_excerpt_range_label(fb,excerpt_dictionary_action(card),excerpt_label);
    app_font_restore_reading(face);
    epd_set_rotation(previous);
}
