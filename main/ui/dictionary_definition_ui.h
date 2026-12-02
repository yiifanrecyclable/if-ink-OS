/* SPDX-License-Identifier: Apache-2.0 */
#pragma once
#include <string.h>
#include "book_hyphen.h"
#include "ttf_font.h"

typedef struct {
    const char *start, *end, *next;
    bool hyphen, wrapped;
} dictionary_definition_line_t;

static inline bool dictionary_definition_english(const char *text) {
    bool latin = false;
    for (const char *at = text, *end = text + strlen(text); at < end;) {
        size_t bytes;
        uint32_t cp = book_word_cp(at,end,&bytes);
        if (book_latin_letter(cp)) latin = true;
        else if (cp >= 128 && !(cp >= 0x2000 && cp < 0x2070) &&
                 !(cp >= 0x0250 && cp <= 0x036f) && cp != 0xb7) return false;
        at += bytes;
    }
    return latin;
}

static inline dictionary_definition_line_t dictionary_definition_line(const char *section, const char *at,
                                                        const char *end, int px, int width,
                                                        bool english, int dash_width) {
    while (*at == ' ') ++at;
    const char *start = at, *space = NULL, *split = NULL;
    bool hyphen = false, wrapped = false, split_draws_dash = false;
    bool previous_joiner = false;
    uint32_t previous = 0;
    book_hyphen_range_t range = {0};
    int used = 0;
    while (at < end && *at != '\n') {
        size_t n;
        uint32_t cp = book_word_cp(at,end,&n);
        bool previous_part = book_word_part(previous) || previous_joiner;
        bool joiner = previous_part && book_word_joiner(cp,at+n,end);
        bool continues = previous_part && (book_word_part(cp) || joiner);
        if (english && continues && previous == '-') {
            split = at;
            split_draws_dash = false;
        } else if (continues && book_hyphen_fits_range(range,at) && used+dash_width <= width) {
            split = at;
            split_draws_dash = true;
        }
        if (cp == ' ') space = at;
        char glyph[5] = {0};
        memcpy(glyph,at,n);
        int advance = ttf_text_width_px(px,glyph);
        if (used + advance > width && at > start) {
            if (continues && split) {
                at = split;
                hyphen = split_draws_dash;
            } else if (space && space > start) at = space;
            wrapped = true;
            break;
        }
        if (!continues) {
            split = NULL;
            range = english && book_latin_letter(cp) &&
                (at > start || !book_word_before(section,at)) ? book_hyphen_range(at,end) : (book_hyphen_range_t){0};
        }
        previous = cp;
        previous_joiner = joiner;
        used += advance;
        at += n;
    }
    const char *tail = at;
    while (tail > start && tail[-1] == ' ') --tail;
    while (*at == ' ') ++at;
    if (*at == '\n') { ++at; wrapped = false; }
    return (dictionary_definition_line_t){start,tail,at,hyphen,wrapped && at < end};
}
