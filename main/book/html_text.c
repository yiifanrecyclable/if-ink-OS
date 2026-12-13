/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 *
 * 中文：单遍提取章节文字，折叠空白并保留非空块和标题标记。
 * English: Extract chapter text in one pass, collapsing whitespace and preserving nonempty blocks and headings.
 *
 * 冻结：不执行脚本、不加载资源；输出有界，失败释放全部临时分配。
 * Frozen: Never execute scripts or load resources; bound output and release temporary allocations on failure.
 */
#include "html_text.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "esp_heap_caps.h"

#define PSRAM_CAPS (MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)
#define HTML_IMAGE_MAX 256u
#define HTML_IMAGE_PATH_MAX 511u
#define CSS_RULE_MAX 64u
#define CSS_ANCESTOR_MAX 24u
#define NOTE_IMAGE_MAX_SIDE 48u

enum {
    CSS_ALIGN = 1u << 0,
    CSS_INDENT = 1u << 1,
    CSS_BEFORE = 1u << 2,
    CSS_AFTER = 1u << 3,
};

typedef struct {
    uint8_t mask, align, indent, before, after;
} css_style_t;

typedef struct {
    char selector[32], ancestor[32];
    css_style_t style;
    bool direct;
} css_rule_t;

typedef struct {
    const char *classes;
    size_t class_len;
    char tag[16];
} css_element_t;

typedef struct {
    char tag[16];
    size_t start;
    unsigned depth;
    bool matched, unsupported;
} note_region_t;

typedef struct {
    html_text_t text;
    size_t text_cap, block_cap, start;
    size_t stored_len, stored_images, position_cap;
    bool stored_block, stored_space;
    size_t link_cap, link_start;
    char link_href[HTML_LINK_HREF_CAP];
    char link_image_label[HTML_NOTE_LABEL_CAP];
    const char *block_anchor, *link_anchor, *link_block_anchor;
    size_t block_anchor_len, link_anchor_len, link_block_anchor_len;
    unsigned navigation_depth;
    char navigation_tag[16];
    html_note_image_probe_fn image_probe;
    void *image_probe_ctx;
    note_region_t note;
    size_t paragraph_start;
    bool paragraph_open, paragraph_matched, paragraph_unsupported;
    bool active, heading, block_heading, space, link_backlink, link_noteref;
    css_style_t current_style, block_style;
    css_rule_t rules[CSS_RULE_MAX];
    size_t rule_count;
    css_element_t ancestors[CSS_ANCESTOR_MAX];
    size_t ancestor_count;
    bool track_ancestors;
} writer_t;

static unsigned char lower(unsigned char c) {
    return c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c;
}

static bool ascii_space(unsigned char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f';
}

static bool name_char(unsigned char c) {
    c = lower(c);
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == ':' || c == '-' || c == '_';
}

static bool name_equal(const char* name, const char* expected) {
    return strcmp(name, expected) == 0;
}

static const char* bounded_case_find(const char* at, const char* end, const char* needle) {
    size_t n = strlen(needle);
    if (!n || (size_t)(end - at) < n) return NULL;
    for (; at + n <= end; ++at) if (!strncasecmp(at, needle, n)) return at;
    return NULL;
}

static void css_apply(css_style_t* dst, const css_style_t* src) {
    if (src->mask & CSS_ALIGN) dst->align = src->align;
    if (src->mask & CSS_INDENT) dst->indent = src->indent;
    if (src->mask & CSS_BEFORE) dst->before = src->before;
    if (src->mask & CSS_AFTER) dst->after = src->after;
    dst->mask |= src->mask;
}

static uint8_t css_length_percent(const char* value, size_t len) {
    while (len && ascii_space((unsigned char)*value)) { ++value; --len; }
    char number[20];
    size_t n = 0;
    while (n < len && n + 1 < sizeof(number) &&
           ((value[n] >= '0' && value[n] <= '9') || value[n] == '.')) {
        number[n] = value[n]; ++n;
    }
    number[n] = 0;
    if (!n) return 0;
    double amount = strtod(number, NULL), percent = amount * 100.0;
    const char* unit = value + n;
    size_t units = len - n;
    while (units && ascii_space((unsigned char)*unit)) { ++unit; --units; }
    if (units >= 2 && !strncasecmp(unit, "px", 2)) percent = amount * 100.0 / 16.0;
    else if (units >= 2 && !strncasecmp(unit, "pt", 2)) percent = amount * 100.0 / 12.0; // 12 pt = 16 CSS px.
    else if (units >= 1 && *unit == '%') percent = amount;
    if (percent < 0) percent = 0;
    if (percent > 250) percent = 250;
    return (uint8_t)(percent + 0.5);
}

static void css_declarations(const char* at, const char* end, css_style_t* style) {
    while (at < end) {
        while (at < end && (ascii_space((unsigned char)*at) || *at == ';')) ++at;
        const char* key = at;
        while (at < end && *at != ':' && *at != ';') ++at;
        if (at == end || *at != ':') { while (at < end && *at++ != ';') {} continue; }
        const char* key_end = at++;
        while (key_end > key && ascii_space((unsigned char)key_end[-1])) --key_end;
        while (at < end && ascii_space((unsigned char)*at)) ++at;
        const char* value = at;
        while (at < end && *at != ';') ++at;
        const char* value_end = at;
        while (value_end > value && ascii_space((unsigned char)value_end[-1])) --value_end;
        size_t kn = (size_t)(key_end - key), vn = (size_t)(value_end - value);
        if (kn == 10 && !strncasecmp(key, "text-align", 10)) {
            style->align = HTML_ALIGN_DEFAULT;
            if (vn == 6 && !strncasecmp(value, "center", 6)) style->align = HTML_ALIGN_CENTER;
            else if (vn == 5 && !strncasecmp(value, "right", 5)) style->align = HTML_ALIGN_RIGHT;
            else if ((vn == 4 && !strncasecmp(value, "left", 4)) ||
                     (vn == 5 && !strncasecmp(value, "start", 5))) style->align = HTML_ALIGN_LEFT;
            style->mask |= CSS_ALIGN;
        } else if (kn == 11 && !strncasecmp(key, "text-indent", 11)) {
            style->indent = css_length_percent(value, vn); style->mask |= CSS_INDENT;
        } else if (kn == 10 && !strncasecmp(key, "margin-top", 10)) {
            style->before = css_length_percent(value, vn); style->mask |= CSS_BEFORE;
        } else if (kn == 13 && !strncasecmp(key, "margin-bottom", 13)) {
            style->after = css_length_percent(value, vn); style->mask |= CSS_AFTER;
        }
    }
}

// 只接收标签、单类名或标签加单类名。/ Accept only a tag, one class, or a tag with one class.
static bool css_simple_selector(const char *at, const char *end, char out[32]) {
    size_t len = (size_t)(end - at);
    if (!len || len >= 32) return false;
    bool class_seen = false;
    for (size_t i = 0; i < len; ++i) {
        unsigned char c = (unsigned char)at[i];
        if (c == '.') {
            if (class_seen || i + 1 == len) return false;
            class_seen = true;
        } else if (!name_char(c) || c == ':') return false;
        out[i] = (char)lower(c);
    }
    out[len] = 0;
    return true;
}

static void css_add_rule(writer_t *w, const char *at, const char *end, const css_style_t *style) {
    while (at < end && ascii_space((unsigned char)*at)) ++at;
    while (end > at && ascii_space((unsigned char)end[-1])) --end;
    if (w->rule_count == CSS_RULE_MAX || !style->mask) return;
    const char *split = at;
    while (split < end && !ascii_space((unsigned char)*split) && *split != '>') ++split;
    css_rule_t rule = {.style = *style};
    if (split != end) {
        if (!css_simple_selector(at, split, rule.ancestor)) return;
        at = split;
        while (at < end && ascii_space((unsigned char)*at)) ++at;
        if (at < end && *at == '>') {
            rule.direct = true;
            ++at;
            while (at < end && ascii_space((unsigned char)*at)) ++at;
        }
    }
    if (!css_simple_selector(at, end, rule.selector)) return;
    w->track_ancestors |= rule.ancestor[0] != 0;
    w->rules[w->rule_count++] = rule;
}

// 函数和属性中的逗号不分隔选择器。/ Commas inside functions or attributes do not split selectors.
static const char *css_selector_end(const char *at, const char *end) {
    size_t nested = 0;
    char quote = 0;
    for (; at < end; ++at) {
        char c = *at;
        if (c == '\\' && end - at > 1) { ++at; continue; }
        if (quote) { if (c == quote) quote = 0; }
        else if (c == '\'' || c == '"') quote = c;
        else if (c == '/' && end - at >= 2 && at[1] == '*') {
            const char *close = bounded_case_find(at + 2, end, "*/");
            if (!close) return end;
            at = close + 1;
        }
        else if (c == '(' || c == '[') ++nested;
        else if ((c == ')' || c == ']') && nested) --nested;
        else if (c == ',' && !nested) break;
    }
    return at;
}

static const char *css_rule_end(const char *open, const char *end) {
    size_t depth = 1;
    char quote = 0;
    for (const char *at = open + 1; at < end; ++at) {
        char c = *at;
        if (c == '\\' && end - at > 1) { ++at; continue; }
        if (quote) { if (c == quote) quote = 0; }
        else if (c == '\'' || c == '"') quote = c;
        else if (c == '/' && end - at >= 2 && at[1] == '*') {
            const char *close = bounded_case_find(at + 2, end, "*/");
            if (!close) return end;
            at = close + 1;
        } else if (c == '{') ++depth;
        else if (c == '}' && --depth == 0) return at;
    }
    return end;
}

static void css_parse_rules(writer_t* w, const char* at, const char* end) {
    while (at < end) {
        while (at < end && ascii_space((unsigned char)*at)) ++at;
        if (end - at >= 2 && at[0] == '/' && at[1] == '*') {
            const char* close = bounded_case_find(at + 2, end, "*/");
            at = close ? close + 2 : end;
            continue;
        }
        if (at < end && *at == '@') {
            const char* semi = memchr(at, ';', (size_t)(end - at));
            const char* brace = memchr(at, '{', (size_t)(end - at));
            if (semi && (!brace || semi < brace)) { at = semi + 1; continue; }
        }
        const char* open = at;
        while (open < end && *open != '{') ++open;
        if (open == end) break;
        const char* shut = css_rule_end(open, end);
        if (shut == end) break;
        if (*at == '@') { at = shut + 1; continue; }
        css_style_t style = {0};
        css_declarations(open + 1, shut, &style);
        const char* selector = at;
        while (selector < open) {
            const char* next = css_selector_end(selector, open);
            css_add_rule(w, selector, next, &style);
            selector = next == open ? open : next + 1;
        }
        at = shut + 1;
    }
}

static void css_parse_styles(writer_t* w, const char* html, size_t len) {
    const char* at = html;
    const char* end = html + len;
    while ((at = bounded_case_find(at, end, "<style"))) {
        const char* body = memchr(at, '>', (size_t)(end - at));
        if (!body) break;
        ++body;
        const char* close = bounded_case_find(body, end, "</style");
        if (!close) break;
        css_parse_rules(w, body, close);
        at = close + 7;
    }
}

static bool attr_value(const char* at, const char* end, const char* wanted,
                       const char** value_out, size_t* length_out) {
    size_t wanted_len = strlen(wanted);
    while (at < end) {
        while (at < end && (ascii_space((unsigned char)*at) || *at == '/')) ++at;
        const char* name = at;
        while (at < end && name_char((unsigned char)*at)) ++at;
        size_t n = (size_t)(at - name);
        while (at < end && ascii_space((unsigned char)*at)) ++at;
        if (at >= end || *at++ != '=') continue;
        while (at < end && ascii_space((unsigned char)*at)) ++at;
        if (at >= end) break;
        char quote = (*at == '\'' || *at == '"') ? *at++ : 0;
        const char* value = at;
        while (at < end && (quote ? *at != quote : !ascii_space((unsigned char)*at) && *at != '>')) ++at;
        size_t length = (size_t)(at - value);
        if (quote && at < end) ++at;
        if (n == wanted_len && !strncasecmp(name, wanted, n)) {
            *value_out = value; *length_out = length; return true;
        }
    }
    return false;
}

static bool class_has(const char* classes, size_t len, const char* wanted) {
    size_t n = strlen(wanted);
    for (size_t i = 0; i < len;) {
        while (i < len && ascii_space((unsigned char)classes[i])) ++i;
        size_t start = i;
        while (i < len && !ascii_space((unsigned char)classes[i])) ++i;
        if (i - start == n && !strncasecmp(classes + start, wanted, n)) return true;
    }
    return false;
}

static bool tag_anchor(const char *at, const char *end, const char **value, size_t *len) {
    return attr_value(at, end, "id", value, len) || attr_value(at, end, "xml:id", value, len) ||
           attr_value(at, end, "name", value, len);
}

static bool css_element_matches(const char *selector, const char *tag, const char *classes, size_t class_len) {
    const char *dot = strchr(selector, '.');
    if (!dot) return !strcmp(selector, tag);
    size_t tag_len = (size_t)(dot - selector);
    return (!tag_len || (strlen(tag) == tag_len && !memcmp(selector, tag, tag_len))) &&
        classes && class_has(classes, class_len, dot + 1);
}

static bool css_scope_matches(const writer_t *w, const css_rule_t *rule) {
    if (!rule->ancestor[0]) return true;
    if (!w->track_ancestors) return false;
    for (size_t i = w->ancestor_count; i > 0; --i) {
        const css_element_t *parent = &w->ancestors[i - 1];
        if (css_element_matches(rule->ancestor, parent->tag, parent->classes, parent->class_len)) return true;
        if (rule->direct) break;
    }
    return false;
}

static void css_track_element(writer_t *w, const char *tag, const char *attrs, const char *attrs_end,
                              bool closing, bool self_closing) {
    if (!w->track_ancestors || (!closing && self_closing)) return;
    if (!*tag) { w->track_ancestors = false; return; }
    if (closing) {
        for (size_t i = w->ancestor_count; i > 0; --i) {
            if (strcmp(tag, w->ancestors[i - 1].tag)) continue;
            w->ancestor_count = i - 1;
            break;
        }
        return;
    }
    static const char *const void_tags[] = {
        "area", "base", "br", "col", "embed", "hr", "img", "input", "link", "meta", "param", "source", "track", "wbr",
    };
    for (size_t i = 0; i < sizeof(void_tags) / sizeof(void_tags[0]); ++i)
        if (!strcmp(tag, void_tags[i])) return;
    if (w->ancestor_count == CSS_ANCESTOR_MAX) {
        // 祖先栈耗尽后安全忽略范围规则。/ Ignore scoped rules once ancestry can no longer be tracked reliably.
        w->track_ancestors = false;
        return;
    }
    css_element_t *element = &w->ancestors[w->ancestor_count++];
    *element = (css_element_t){0};
    memcpy(element->tag, tag, strlen(tag) + 1);
    (void)attr_value(attrs, attrs_end, "class", &element->classes, &element->class_len);
}

static css_style_t style_for(writer_t* w, const char* tag, const char* attrs, const char* attrs_end) {
    css_style_t out = {0};
    const char *classes = NULL, *inline_css = NULL;
    size_t class_len = 0, inline_len = 0;
    (void)attr_value(attrs, attrs_end, "class", &classes, &class_len);
    (void)attr_value(attrs, attrs_end, "style", &inline_css, &inline_len);
    const char *align = NULL;
    size_t align_len = 0;
    if (attr_value(attrs, attrs_end, "align", &align, &align_len)) {
        if (align_len == 6 && !strncasecmp(align, "center", 6)) out.align = HTML_ALIGN_CENTER;
        else if (align_len == 5 && !strncasecmp(align, "right", 5)) out.align = HTML_ALIGN_RIGHT;
        else if (align_len == 4 && !strncasecmp(align, "left", 4)) out.align = HTML_ALIGN_LEFT;
    }
    for (size_t i = 0; i < w->rule_count; ++i) {
        const css_rule_t *rule = &w->rules[i];
        bool matches = (!rule->ancestor[0] && !strcmp(rule->selector, "body")) ||
            css_element_matches(rule->selector, tag, classes, class_len);
        if (matches && css_scope_matches(w, rule)) css_apply(&out, &rule->style);
    }
    if (inline_css) {
        css_style_t inline_style = {0};
        css_declarations(inline_css, inline_css + inline_len, &inline_style);
        css_apply(&out, &inline_style);
    }
    return out;
}

void html_text_free(html_text_t* text) {
    if (!text) return;
    free(text->utf8);
    free(text->blocks);
    free(text->cells);
    free(text->styles);
    free(text->positions.large);
    for (size_t i = 0; i < text->image_count; ++i) free(text->images[i]);
    free(text->images);
    for (size_t i = 0; i < text->link_count; ++i) free(text->links[i].href);
    free(text->links);
    *text = (html_text_t){0};
}

static esp_err_t reserve_text(writer_t* w, size_t extra) {
    if (extra > HTML_TEXT_MAX_BYTES - w->text.len) return ESP_ERR_INVALID_SIZE;
    size_t need = w->text.len + extra + 1;
    if (need <= w->text_cap) return ESP_OK;
    size_t cap = w->text_cap ? w->text_cap : 256;
    while (cap < need) {
        if (cap > (HTML_TEXT_MAX_BYTES + 1) / 2) { cap = HTML_TEXT_MAX_BYTES + 1; break; }
        cap *= 2;
    }
    char* text = heap_caps_realloc(w->text.utf8, cap, PSRAM_CAPS);
    if (!text) return ESP_ERR_NO_MEM;
    w->text.utf8 = text;
    w->text_cap = cap;
    return ESP_OK;
}

static esp_err_t finish_block(writer_t* w) {
    w->space = false;
    if (!w->active) return ESP_OK;
    if (w->text.count == HTML_TEXT_MAX_BLOCKS) return ESP_ERR_INVALID_SIZE;
    if (w->text.count == w->block_cap) {
        size_t cap = w->block_cap ? w->block_cap * 2 : 32;
        if (cap > HTML_TEXT_MAX_BLOCKS) cap = HTML_TEXT_MAX_BLOCKS;
        blk_t* blocks = heap_caps_realloc(w->text.blocks, cap * sizeof(*blocks), PSRAM_CAPS);
        if (!blocks) return ESP_ERR_NO_MEM;
        w->text.blocks = blocks;
        w->block_cap = cap;
    }
    w->text.blocks[w->text.count++] = (blk_t){
        .offset = w->start, .len = w->text.len - w->start, .heading = w->block_heading, .image = -1,
        .align = w->block_style.align,
        .indent_percent = w->block_style.indent,
        .margin_before_percent = w->block_style.before,
        .margin_after_percent = w->block_style.after,
    };
    w->active = false;
    return ESP_OK;
}

static bool blank_cp(uint32_t cp) {
    return cp == 0xa0 || (cp < 128 && ascii_space((unsigned char)cp));
}

static esp_err_t emit(writer_t* w, uint32_t cp) {
    if (blank_cp(cp)) {
        if (w->active) w->space = true;
        return ESP_OK;
    }
    char bytes[4];
    size_t n;
    if (cp < 0x80) { bytes[0] = (char)cp; n = 1; }
    else if (cp < 0x800) {
        bytes[0] = (char)(0xc0 | (cp >> 6)); bytes[1] = (char)(0x80 | (cp & 63)); n = 2;
    } else if (cp < 0x10000) {
        bytes[0] = (char)(0xe0 | (cp >> 12)); bytes[1] = (char)(0x80 | ((cp >> 6) & 63));
        bytes[2] = (char)(0x80 | (cp & 63)); n = 3;
    } else {
        bytes[0] = (char)(0xf0 | (cp >> 18)); bytes[1] = (char)(0x80 | ((cp >> 12) & 63));
        bytes[2] = (char)(0x80 | ((cp >> 6) & 63)); bytes[3] = (char)(0x80 | (cp & 63)); n = 4;
    }
    bool separator = !w->active && w->text.count > 0;
    esp_err_t err = reserve_text(w, n + (separator || w->space ? 1 : 0));
    if (err != ESP_OK) return err;
    if (!w->active) {
        if (separator) w->text.utf8[w->text.len++] = '\n';
        w->start = w->text.len;
        w->active = true;
        w->block_heading = w->heading;
        w->block_style = w->current_style;
    } else if (w->space) w->text.utf8[w->text.len++] = ' ';
    w->space = false;
    memcpy(w->text.utf8 + w->text.len, bytes, n);
    w->text.len += n;
    return ESP_OK;
}

// 同时计数旧版排版的字节位置，无需第二份正文。/ Count legacy positions without keeping a second text buffer.
static size_t glyph_bytes(uint32_t cp) {
    return cp < 0x80 ? 1 : cp < 0x800 ? 2 : cp < 0x10000 ? 3 : 4;
}

static void finish_stored_block(writer_t *w) {
    w->stored_block = w->stored_space = false;
}

static size_t emit_stored(writer_t *w, uint32_t cp) {
    if (blank_cp(cp)) {
        w->stored_space = w->stored_block;
        return w->stored_len;
    }
    if (w->stored_block ? w->stored_space : w->stored_len != 0) ++w->stored_len;
    size_t start = w->stored_len;
    w->stored_len += glyph_bytes(cp);
    w->stored_block = true;
    w->stored_space = false;
    return start;
}

static esp_err_t position_checkpoint(writer_t *w, size_t stored, size_t layout) {
    html_positions_t *map = &w->text.positions;
    size_t count = map->count;
    html_position_t *positions = map->large ? map->large : map->small;
    html_position_t previous = count ? positions[count - 1] : (html_position_t){0};
    if (stored + previous.layout == layout + previous.stored) return ESP_OK;
    size_t cap = map->large ? w->position_cap : sizeof(map->small) / sizeof(map->small[0]);
    if (count == cap) {
        cap *= 2;
        positions = heap_caps_realloc(map->large, cap * sizeof(*positions), PSRAM_CAPS);
        if (!positions) return ESP_ERR_NO_MEM;
        if (!map->large) memcpy(positions, map->small, sizeof(map->small));
        map->large = positions;
        w->position_cap = cap;
    }
    positions[map->count++] = (html_position_t){stored, layout};
    return ESP_OK;
}

size_t html_position_convert(const html_positions_t *map, size_t offset, bool to_layout) {
    const html_position_t *positions = map->large ? map->large : map->small;
    size_t low = 0, high = map->count;
    while (low < high) {
        size_t mid = low + (high - low) / 2;
        size_t from = to_layout ? positions[mid].stored : positions[mid].layout;
        if (from <= offset) low = mid + 1;
        else high = mid;
    }
    html_position_t previous = low ? positions[low - 1] : (html_position_t){0};
    size_t target = to_layout ? previous.layout + (offset - previous.stored) :
                               previous.stored + (offset - previous.layout);
    if (low < map->count) {
        size_t next = to_layout ? positions[low].layout : positions[low].stored;
        if (target > next) target = next;
    }
    return target;
}

// 实体查找有固定上限；未知名称原样保留，非法数值替换为 U+FFFD。
// Bound entity lookahead; preserve unknown names and replace invalid numeric values with U+FFFD.
static size_t entity(const char* s, size_t len, uint32_t* cp) {
    size_t end = 1;
    while (end < len && end <= 32 && s[end] != ';' && !ascii_space((unsigned char)s[end]) && s[end] != '&' && s[end] != '<') end++;
    if (end >= len || end > 32 || s[end] != ';') return 0;
    static const struct { const char* name; uint32_t cp; } names[] = {
        {"amp", '&'}, {"lt", '<'}, {"gt", '>'}, {"quot", '"'}, {"apos", '\''}, {"nbsp", ' '},
    };
    if (end > 2 && s[1] == '#') {
        size_t i = 2;
        unsigned base = 10;
        if (i < end && (s[i] == 'x' || s[i] == 'X')) { base = 16; i++; }
        if (i == end) return 0;
        uint32_t value = 0;
        bool overflow = false;
        for (; i < end; i++) {
            unsigned char c = lower((unsigned char)s[i]);
            unsigned digit = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : 255;
            if (digit >= base) return 0;
            if (value > (0x10ffffu - digit) / base) overflow = true;
            else if (!overflow) value = value * base + digit;
        }
        *cp = overflow || !value || (value >= 0xd800 && value <= 0xdfff) ? 0xfffd : value;
        return end + 1;
    }
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        if (strlen(names[i].name) == end - 1 && memcmp(s + 1, names[i].name, end - 1) == 0) {
            *cp = names[i].cp;
            return end + 1;
        }
    }
    return 0;
}

static size_t utf8(const char* s, size_t len, uint32_t* cp) {
    const unsigned char* p = (const unsigned char*)s;
    if (p[0] && p[0] < 0x80) { *cp = p[0]; return 1; }
    size_t n = p[0] >= 0xc2 && p[0] <= 0xdf ? 2 : p[0] >= 0xe0 && p[0] <= 0xef ? 3 : p[0] >= 0xf0 && p[0] <= 0xf4 ? 4 : 0;
    if (!n || n > len) return 0;
    uint32_t value = p[0] & (0x7f >> n);
    for (size_t i = 1; i < n; i++) {
        if ((p[i] & 0xc0) != 0x80) return 0;
        value = (value << 6) | (p[i] & 63);
    }
    if ((n == 2 && value < 0x80) || (n == 3 && value < 0x800) || (n == 4 && value < 0x10000) ||
        value > 0x10ffff || (value >= 0xd800 && value <= 0xdfff)) return 0;
    *cp = value;
    return n;
}

static bool block_tag(const char* name) {
    static const char* const tags[] = {"p", "div", "li", "tr", "br", "hr", "blockquote"};
    if (name[0] == 'h' && name[1] >= '1' && name[1] <= '6' && !name[2]) return true;
    for (size_t i = 0; i < sizeof(tags) / sizeof(tags[0]); i++) if (name_equal(name, tags[i])) return true;
    return false;
}

// 识别常见惰性图片属性及 SVG 引用，并解码路径中的 XML 实体。
// Recognize common lazy image attributes and SVG references, decoding XML entities in paths.
static bool image_attr(const char* at, const char* end, bool object,
                       char path[HTML_IMAGE_PATH_MAX + 1]) {
    static const char* const image_names[] = {
        "data-src", "data-original", "data-lazy-src", "src", "xlink:href", "href", "srcset", "data-srcset"
    };
    const char* value = NULL; size_t length = 0;
    if (object) {
        if (!attr_value(at, end, "data", &value, &length)) return false;
    } else {
        for (size_t i = 0; i < sizeof(image_names) / sizeof(image_names[0]); ++i) {
            if (attr_value(at, end, image_names[i], &value, &length) && length &&
                !(length >= 5 && !strncasecmp(value, "data:", 5))) {
                if (strstr(image_names[i], "srcset")) {
                    while (length && ascii_space((unsigned char)*value)) { ++value; --length; }
                    size_t n = 0;
                    while (n < length && !ascii_space((unsigned char)value[n]) && value[n] != ',') ++n;
                    length = n;
                }
                break;
            }
        }
    }
    if (!value || !length || length > HTML_IMAGE_PATH_MAX ||
        (length >= 5 && !strncasecmp(value, "data:", 5))) return false;
    size_t used = 0;
    for (size_t i = 0; i < length;) {
        uint32_t cp = 0;
        size_t consumed = value[i] == '&' ? entity(value + i, length - i, &cp) : 0;
        if (consumed) {
            char bytes[4]; size_t count = 0;
            if (cp < 0x80) bytes[count++] = (char)cp;
            else if (cp < 0x800) {
                bytes[count++] = (char)(0xc0 | (cp >> 6));
                bytes[count++] = (char)(0x80 | (cp & 63));
            } else if (cp < 0x10000) {
                bytes[count++] = (char)(0xe0 | (cp >> 12));
                bytes[count++] = (char)(0x80 | ((cp >> 6) & 63));
                bytes[count++] = (char)(0x80 | (cp & 63));
            } else {
                bytes[count++] = (char)(0xf0 | (cp >> 18));
                bytes[count++] = (char)(0x80 | ((cp >> 12) & 63));
                bytes[count++] = (char)(0x80 | ((cp >> 6) & 63));
                bytes[count++] = (char)(0x80 | (cp & 63));
            }
            if (used + count > HTML_IMAGE_PATH_MAX) return false;
            memcpy(path + used, bytes, count); used += count; i += consumed;
        } else {
            if (used == HTML_IMAGE_PATH_MAX) return false;
            path[used++] = value[i++];
        }
    }
    path[used] = 0;
    return used != 0;
}

static esp_err_t add_image(writer_t* w, const char* path) {
    if (w->text.image_count == HTML_IMAGE_MAX) return ESP_OK;
    esp_err_t err = finish_block(w);
    if (err != ESP_OK) return err;
    char** images = heap_caps_realloc(w->text.images, (w->text.image_count + 1) * sizeof(char*), PSRAM_CAPS);
    if (!images) return ESP_ERR_NO_MEM;
    w->text.images = images;
    size_t n = strlen(path) + 1;
    char* copy = heap_caps_malloc(n, PSRAM_CAPS);
    if (!copy) return ESP_ERR_NO_MEM;
    memcpy(copy, path, n);
    w->text.images[w->text.image_count] = copy;
    int index = (int)w->text.image_count++;
    err = emit(w, 0xfffc);
    if (err != ESP_OK) return err;
    err = finish_block(w);
    if (err == ESP_OK) w->text.blocks[w->text.count - 1].image = index;
    return err;
}

static void finish_link(writer_t *w) {
    if (!w->link_href[0]) return;
    size_t start = w->link_start;
    while (start < w->text.len && ascii_space((unsigned char)w->text.utf8[start])) ++start;
    if (start < w->text.len && w->text.link_count < HTML_LINK_MAX) {
        if (w->text.link_count == w->link_cap) {
            size_t cap = w->link_cap ? w->link_cap * 2 : 8;
            html_link_t *links = heap_caps_realloc(w->text.links, cap * sizeof(*links), PSRAM_CAPS);
            if (links) { w->text.links = links; w->link_cap = cap; }
        }
        if (w->text.link_count < w->link_cap) {
            size_t bytes = strlen(w->link_href) + 1;
            const size_t anchor_len = w->link_anchor_len;
            const size_t anchor_bytes = anchor_len ? anchor_len + 1 : 0;
            const size_t block_len = w->link_block_anchor_len;
            char *href = heap_caps_malloc(bytes + anchor_bytes + (block_len ? block_len + 1 : 0), PSRAM_CAPS);
            if (href) {
                memcpy(href, w->link_href, bytes);
                char *anchor = NULL;
                if (anchor_len) {
                    anchor = href + bytes;
                    memcpy(anchor, w->link_anchor, anchor_len);
                    anchor[anchor_len] = 0;
                }
                char *block_anchor = anchor;
                if (block_len) {
                    block_anchor = href + bytes + anchor_bytes;
                    memcpy(block_anchor, w->link_block_anchor, block_len);
                    block_anchor[block_len] = 0;
                }
                w->text.links[w->text.link_count++] = (html_link_t){
                    .start = start, .end = w->text.len, .href = href, .anchor = anchor,
                    .block_anchor = block_anchor, .navigation = w->navigation_depth != 0,
                    .backlink = w->link_backlink, .noteref = w->link_noteref,
                };
                memcpy(w->text.links[w->text.link_count - 1].image_label,
                       w->link_image_label, sizeof(w->link_image_label));
            }
        }
    }
    w->link_href[0] = 0;
}

static void start_link(writer_t *w, const char *attrs, const char *end) {
    const char *value;
    size_t len;
    if (w->text.link_count == HTML_LINK_MAX || !attr_value(attrs, end, "href", &value, &len) ||
        !len || len >= sizeof(w->link_href)) return;
    size_t out = 0;
    for (size_t i = 0; i < len;) {
        uint32_t cp;
        size_t bytes = value[i] == '&' ? entity(value + i, len - i, &cp) : 0;
        if (bytes) {
            // 仅解码 ASCII URL 实体，保留原始 UTF-8。/ Decode ASCII URL entities and preserve literal UTF-8.
            if (!cp || cp > 127) { w->link_href[0] = 0; return; }
            w->link_href[out++] = (char)cp;
            i += bytes;
        } else w->link_href[out++] = value[i++];
    }
    w->link_href[out] = 0;
    const char *fragment = strchr(w->link_href, '#');
    const char *ext = fragment ? NULL : strrchr(w->link_href, '.');
    if ((fragment && !fragment[1]) || (!fragment && !w->navigation_depth &&
        (!ext || (strcasecmp(ext, ".xhtml") && strcasecmp(ext, ".html") && strcasecmp(ext, ".htm")))) ||
        w->link_href[0] == '/' || strpbrk(w->link_href, ":\\\r\n")) {
        w->link_href[0] = 0;
        return;
    }
    w->link_start = w->text.len;
    memset(w->link_image_label, 0, sizeof(w->link_image_label));
    w->link_anchor = w->block_anchor;
    w->link_anchor_len = w->block_anchor_len;
    w->link_block_anchor = w->block_anchor;
    w->link_block_anchor_len = 0;
    if (tag_anchor(attrs, end, &value, &len) && len && len < HTML_LINK_ANCHOR_CAP) {
        w->link_anchor = value;
        w->link_anchor_len = len;
        w->link_block_anchor_len = w->block_anchor_len;
    }
    bool role = attr_value(attrs, end, "role", &value, &len);
    w->link_backlink = role && class_has(value, len, "doc-backlink");
    w->link_noteref = role && class_has(value, len, "doc-noteref");
    if (attr_value(attrs, end, "epub:type", &value, &len)) {
        w->link_backlink |= class_has(value, len, "backlink");
        w->link_noteref |= class_has(value, len, "noteref");
    }
}

static void open_navigation(writer_t *w, const char *name, const char *attrs, const char *end) {
    if (w->navigation_depth) {
        if (name_equal(name, w->navigation_tag)) ++w->navigation_depth;
        return;
    }
    if (!name_equal(name, "nav")) {
        static const char *const containers[] = {"body", "div", "section", "aside", "article", "main", "ol", "ul"};
        size_t i = 0;
        while (i < sizeof(containers) / sizeof(*containers) && !name_equal(name, containers[i])) ++i;
        if (i == sizeof(containers) / sizeof(*containers)) return;
        const char *value;
        size_t len;
        if (!(attr_value(attrs, end, "epub:type", &value, &len) && class_has(value, len, "toc")) &&
            !(attr_value(attrs, end, "role", &value, &len) && class_has(value, len, "doc-toc"))) return;
    }
    finish_link(w);
    memcpy(w->navigation_tag, name, strlen(name) + 1);
    w->navigation_depth = 1;
}

// After the image, accept only space and closing inline tags before </a>.
static bool image_ends_link(const char *at, size_t len) {
    const char *end = at + (len < 512 ? len : 512);
    while (at < end) {
        if (ascii_space((unsigned char)*at)) { ++at; continue; }
        uint32_t cp;
        size_t n = *at == '&' ? entity(at, end - at, &cp) : 0;
        if (n && (cp == 0xa0 || (cp < 128 && ascii_space((unsigned char)cp)))) { at += n; continue; }
        if (end - at < 4 || at[0] != '<' || at[1] != '/') return false;
        at += 2;
        const char *name = at;
        while (at < end && name_char((unsigned char)*at)) ++at;
        size_t count = at - name;
        while (at < end && ascii_space((unsigned char)*at)) ++at;
        if (!count || at == end || *at++ != '>') return false;
        if (count == 1 && lower((unsigned char)*name) == 'a') return true;
        if ((count == 1 && strchr("bisu", lower((unsigned char)*name))) ||
            (count == 2 && !strncasecmp(name, "em", count)) ||
            (count == 3 && (!strncasecmp(name, "sup", count) || !strncasecmp(name, "sub", count) ||
                            !strncasecmp(name, "svg", count))) ||
            (count == 4 && !strncasecmp(name, "span", count)) ||
            (count == 6 && !strncasecmp(name, "strong", count))) continue;
        return false;
    }
    return false;
}

static unsigned image_size_attr(const char *at, const char *end, const char *name) {
    const char *value;
    size_t len;
    if (!attr_value(at, end, name, &value, &len)) return 0;
    while (len && ascii_space((unsigned char)*value)) { ++value; --len; }
    unsigned size = 0;
    while (len && *value >= '0' && *value <= '9') {
        if (size <= NOTE_IMAGE_MAX_SIDE) size = size * 10 + (unsigned)(*value - '0');
        ++value; --len;
    }
    while (len && ascii_space((unsigned char)value[len - 1])) --len;
    return !len || (len == 2 && !strncasecmp(value, "px", 2)) ? size : 0;
}

static const char *note_name_suffix(const char *name) {
    static const char *const prefixes[] = {"footnote", "endnote", "noteref", "noteback", "note", "fnref", "fn", "ftn"};
    if (!name) return NULL;
    for (size_t i = 0; i < sizeof(prefixes) / sizeof(*prefixes); ++i) {
        size_t n = strlen(prefixes[i]);
        if (strncasecmp(name, prefixes[i], n)) continue;
        unsigned char next = (unsigned char)name[n];
        if (!next || next == '_' || next == '-' || next == '.' || (next >= '0' && next <= '9'))
            return name + n + (next == '_' || next == '-');
    }
    return NULL;
}

static bool note_number(const char *value, size_t len, char label[HTML_NOTE_LABEL_CAP]) {
    while (len && ascii_space((unsigned char)*value)) { ++value; --len; }
    while (len && ascii_space((unsigned char)value[len - 1])) --len;
    if (len >= 2 && ((value[0] == '[' && value[len-1] == ']') ||
                    (value[0] == '(' && value[len-1] == ')'))) { ++value; len -= 2; }
    if (!len || len > 3 * (HTML_NOTE_LABEL_CAP - 1)) return false;
    char digits[HTML_NOTE_LABEL_CAP] = {0};
    size_t count = 0;
    while (len && count < sizeof(digits) - 1) {
        uint32_t cp;
        size_t n = *value == '&' ? entity(value, len, &cp) : 0;
        if (!n) n = utf8(value, len, &cp);
        if (!n) return false;
        if (cp >= 0xff10 && cp <= 0xff19) cp = cp - 0xff10 + '0';
        if (cp < '0' || cp > '9') return false;
        digits[count++] = (char)cp;
        value += n;
        len -= n;
    }
    if (len) return false;
    memcpy(label, digits, sizeof(digits));
    return true;
}

static bool image_note_label(writer_t *w, const char *attrs, const char *end, const char *path) {
    const char *fragment = strchr(w->link_href, '#');
    if (!fragment || w->navigation_depth) return false;
    unsigned width = image_size_attr(attrs, end, "width");
    unsigned height = image_size_attr(attrs, end, "height");
    if (width > NOTE_IMAGE_MAX_SIDE || height > NOTE_IMAGE_MAX_SIDE) return false;
    const char *value;
    size_t count;
    char *label = w->link_image_label;
    bool numbered = (attr_value(attrs, end, "alt", &value, &count) && note_number(value, count, label)) ||
                    (attr_value(attrs, end, "title", &value, &count) && note_number(value, count, label));
    const char *suffix = note_name_suffix(fragment + 1);
    const char *leaf = strrchr(path, '/');
    leaf = leaf ? leaf + 1 : path;
    if (!numbered && suffix) numbered = note_number(suffix, strlen(suffix), label);
    if (!w->link_noteref && !w->link_backlink && !suffix &&
        !note_name_suffix(leaf) && !(width && height) &&
        (!*path || !w->image_probe || !w->image_probe(w->image_probe_ctx, path, NOTE_IMAGE_MAX_SIDE))) {
        label[0] = 0;
        return false;
    }
    if (!numbered) label[0] = '*';
    return true;
}

static esp_err_t add_image_note(writer_t *w, size_t stored) {
    esp_err_t err = emit(w, HTML_NOTE_IMAGE_CP);
    if (err != ESP_OK) return err;
    const size_t start = w->text.len - glyph_bytes(HTML_NOTE_IMAGE_CP);
    size_t links = w->text.link_count;
    finish_link(w);
    if (links == w->text.link_count) {
        // Optional link metadata ran out of memory. Keep a legible marker in the text flow.
        w->text.len -= 2;
        w->text.utf8[w->text.len - 1] = '*';
    }
    return stored == SIZE_MAX ? ESP_OK : position_checkpoint(w, stored, start);
}

static bool explicit_note_container(const char *name, const char *attrs, const char *end) {
    if (strcmp(name, "aside") && strcmp(name, "p") && strcmp(name, "li") && strcmp(name, "div") &&
        strcmp(name, "section") && strcmp(name, "dd")) return false;
    const char *value;
    size_t len;
    return (attr_value(attrs, end, "epub:type", &value, &len) &&
            (class_has(value, len, "footnote") || class_has(value, len, "endnote"))) ||
           (attr_value(attrs, end, "role", &value, &len) &&
            (class_has(value, len, "doc-footnote") || class_has(value, len, "doc-endnote")));
}

static void note_has_rich_content(writer_t *w) {
    if (w->note.depth) w->note.unsupported = true;
    if (w->paragraph_open) w->paragraph_unsupported = true;
}

static void record_note_region(writer_t *w, const char *name, const char *attrs, const char *end,
                               bool closing, bool self_closing, bool matched, size_t next_text) {
    note_region_t *note = &w->note;
    if (closing) {
        if (!strcmp(name, "p")) {
            if (w->paragraph_open && w->paragraph_matched && !w->paragraph_unsupported &&
                w->text.note_kind == HTML_NOTE_NONE &&
                w->text.len > w->paragraph_start) {
                w->text.note_start = w->paragraph_start;
                w->text.note_end = w->text.len;
                w->text.note_kind = HTML_NOTE_PARAGRAPH;
            }
            w->paragraph_open = false;
        }
        if (note->depth && !strcmp(note->tag, name) && !--note->depth) {
            if (note->matched) {
                if (note->unsupported || w->text.len <= note->start) w->text.note_kind = HTML_NOTE_NONE;
                else {
                    w->text.note_start = note->start;
                    w->text.note_end = w->text.len;
                    w->text.note_kind = HTML_NOTE_EXPLICIT;
                }
            }
        }
        return;
    }
    if (!self_closing && !strcmp(name, "p")) {
        w->paragraph_open = true;
        w->paragraph_start = next_text;
        w->paragraph_matched = false;
        w->paragraph_unsupported = false;
    }
    if (note->depth) {
        if (!self_closing) {
            if (!strcmp(note->tag, name)) ++note->depth;
            if (explicit_note_container(name, attrs, end)) note->unsupported = true;
        }
    } else if (!self_closing && explicit_note_container(name, attrs, end)) {
        *note = (note_region_t){.start = w->text.len, .depth = 1};
        memcpy(note->tag, name, strlen(name) + 1);
    }
    if (matched) {
        if (note->depth) {
            note->matched = true;
            w->text.anchor_in_note = true;
        }
        if (w->paragraph_open && next_text == w->paragraph_start) w->paragraph_matched = true;
    }
    if (!strcmp(name, "table") || !strcmp(name, "math") || !strcmp(name, "video") || !strcmp(name, "audio"))
        note_has_rich_content(w);
}

static void record_toc_targets(html_toc_target_t *targets, size_t count, size_t source,
                               const char *attrs, const char *end, size_t offset, bool has_source_targets) {
    const char *id = NULL;
    size_t id_len = 0;
    (void)tag_anchor(attrs, end, &id, &id_len);
    if (!id_len && !has_source_targets) return;
    for (size_t i = 0; i < count; ++i) {
        html_toc_target_t *target = &targets[i];
        if (target->text_offset != SIZE_MAX) continue;
        if (source == target->source_offset ||
            (id_len && target->anchor && strlen(target->anchor) == id_len &&
             !memcmp(id, target->anchor, id_len))) target->text_offset = offset;
    }
}

esp_err_t html_to_blocks_with_toc(const char *html, size_t len, const char *css, size_t css_len,
                                 const char *anchor, size_t source_offset, size_t *anchor_offset,
                                 html_note_image_probe_fn probe, void *probe_ctx,
                                 html_toc_target_t *targets, size_t target_count, html_text_t *out) {
    if (!out) return ESP_ERR_INVALID_ARG;
    *out = (html_text_t){0};
    if (anchor_offset) *anchor_offset = anchor || source_offset != SIZE_MAX ? SIZE_MAX : 0;
    if ((!html && len) || (!css && css_len)) return ESP_ERR_INVALID_ARG;
    if (len > HTML_TEXT_MAX_BYTES) return ESP_ERR_INVALID_SIZE;
    bool has_source_targets = false;
    for (size_t i = 0; i < target_count; ++i) {
        targets[i].text_offset = SIZE_MAX;
        has_source_targets |= targets[i].source_offset != SIZE_MAX;
    }
    // CSS 规则表放入 PSRAM，避免嵌套阅读回调占满主任务栈。/ Keep CSS rules in PSRAM instead of the nested reader callback stack.
    writer_t *w = heap_caps_calloc(1, sizeof(*w), PSRAM_CAPS);
    if (!w) return ESP_ERR_NO_MEM;
    w->image_probe = probe;
    w->image_probe_ctx = probe_ctx;
    if (css_len) css_parse_rules(w, css, css + css_len);
    if (len) css_parse_styles(w, html, len);
    esp_err_t err = ESP_OK;
    char skip[16] = "";
    bool resume_head = false;
    size_t pos = len >= 3 && memcmp(html, "\xef\xbb\xbf", 3) == 0 ? 3 : 0;
    while (pos < len) {
        if ((!skip[0] || name_equal(skip, "head")) && len - pos >= 4 && memcmp(html + pos, "<!--", 4) == 0) {
            pos += 4;
            while (len - pos >= 3 && memcmp(html + pos, "-->", 3)) pos++;
            pos = len - pos >= 3 ? pos + 3 : len;
            continue;
        }
        if (html[pos] == '<') {
            size_t tag_offset = pos;
            size_t at = pos + 1;
            bool closing = at < len && html[at] == '/';
            if (closing) at++;
            size_t start = at;
            while (at < len && name_char((unsigned char)html[at])) at++;
            char name[16] = "";
            size_t name_len = at - start;
            if (name_len < sizeof(name)) {
                for (size_t i = 0; i < name_len; i++) name[i] = (char)lower((unsigned char)html[start + i]);
            }
            bool head_child = name_equal(skip, "head") && !closing &&
                              (name_equal(name, "script") || name_equal(name, "style"));
            if (skip[0] && !head_child && (!closing || !name_equal(name, skip))) { pos++; continue; }
            bool declaration = start < len && (html[start] == '!' || html[start] == '?');
            unsigned char initial = start < len ? lower((unsigned char)html[start]) : 0;
            if ((name_len && initial >= 'a' && initial <= 'z') || declaration) {
                char quote = 0;
                size_t end = at;
                for (; end < len; end++) {
                    char c = html[end];
                    if (quote) { if (c == quote) quote = 0; }
                    else if (c == '\'' || c == '"') quote = c;
                    else if (c == '>') break;
                }
                if (end == len) { err = ESP_ERR_INVALID_RESPONSE; goto fail; }
                bool self_closing = end > at && html[end - 1] == '/';
                pos = end + 1;
                if (skip[0]) {
                    if (head_child) {
                        if (!self_closing) { memcpy(skip, name, sizeof(skip)); resume_head = true; }
                    } else if (resume_head) {
                        memcpy(skip, "head", 5);
                        resume_head = false;
                    } else skip[0] = 0;
                    continue;
                }
                if (closing && w->navigation_depth && name_equal(name, w->navigation_tag)) {
                    if (w->navigation_depth == 1) finish_link(w);
                    --w->navigation_depth;
                } else if (!closing && !self_closing) {
                    open_navigation(w, name, html + at, html + end);
                }
                if (name_equal(name, "a")) {
                    finish_link(w);
                    if (!closing && !self_closing) start_link(w, html + at, html + end);
                }
                if (!closing && (name_equal(name, "img") || name_equal(name, "image") ||
                                 name_equal(name, "svg:image") || name_equal(name, "object"))) {
                    char path[HTML_IMAGE_PATH_MAX + 1] = {0};
                    bool object = name_equal(name, "object");
                    size_t previous_images = w->text.image_count;
                    bool has_path = image_attr(html + at, html + end, object, path);
                    size_t stored = SIZE_MAX;
                    if (has_path && w->stored_images < HTML_IMAGE_MAX) {
                        ++w->stored_images;
                        finish_stored_block(w);
                        stored = emit_stored(w, HTML_NOTE_IMAGE_CP);
                        finish_stored_block(w);
                    }
                    if (!object && w->link_href[0] && w->text.len == w->link_start &&
                        image_ends_link(html + pos, len - pos) &&
                        image_note_label(w, html + at, html + end, has_path ? path : ""))
                        err = add_image_note(w, stored);
                    else {
                        note_has_rich_content(w);
                        if (has_path && w->text.image_count < HTML_IMAGE_MAX) {
                            err = add_image(w, path);
                            if (err == ESP_OK && stored != SIZE_MAX)
                                err = position_checkpoint(w, stored, w->text.blocks[w->text.count - 1].offset);
                        }
                    }
                    if (err != ESP_OK) goto fail;
                    if (w->text.image_count > previous_images) {
                        size_t offset = w->text.blocks[w->text.count - 1].offset;
                        if (target_count)
                            record_toc_targets(targets, target_count, tag_offset, html + at, html + end,
                                               offset, has_source_targets);
                        const char *id = NULL;
                        size_t id_len = 0;
                        if (anchor_offset && (tag_offset == source_offset ||
                            (anchor && tag_anchor(html + at, html + end, &id, &id_len) &&
                             strlen(anchor) == id_len && !memcmp(id, anchor, id_len))))
                            *anchor_offset = offset;
                    }
                    if (object) css_track_element(w, name, html + at, html + end, false, self_closing);
                    continue;
                }
                if (!closing && !self_closing && (name_equal(name, "head") || name_equal(name, "style") || name_equal(name, "script"))) {
                    memcpy(skip, name, sizeof(skip));
                } else if (block_tag(name)) {
                    finish_stored_block(w);
                    err = finish_block(w);
                    if (err != ESP_OK) goto fail;
                    w->block_anchor_len = 0;
                    size_t block_anchor_len;
                    if (!closing && !self_closing && tag_anchor(html + at, html + end, &w->block_anchor, &block_anchor_len) &&
                        block_anchor_len < HTML_LINK_ANCHOR_CAP) w->block_anchor_len = block_anchor_len;
                    if (!closing && !self_closing) w->current_style = style_for(w, name, html + at, html + end);
                    else w->current_style = (css_style_t){0};
                    if (name[0] == 'h' && name[1] >= '1' && name[1] <= '3' && !name[2]) w->heading = !closing && !self_closing;
                }
                bool matched = false;
                size_t next_text = w->text.len + (!w->active && w->text.count ? 1 : 0);
                if (target_count && !closing && !skip[0] && !declaration)
                    record_toc_targets(targets, target_count, tag_offset, html + at, html + end,
                                       next_text, has_source_targets);
                if (!closing && !skip[0] && anchor_offset) {
                    const char *value = NULL; size_t length = 0;
                    matched = tag_offset == source_offset;
                    if (!matched && anchor && *anchor &&
                        tag_anchor(html + at, html + end, &value, &length) &&
                        length == strlen(anchor) && !memcmp(value, anchor, length)) matched = true;
                    if (matched)
                        *anchor_offset = next_text;
                }
                if (!skip[0] && anchor_offset && anchor && *anchor)
                    record_note_region(w, name, html + at, html + end, closing, self_closing, matched, next_text);
                if (!skip[0] && !declaration)
                    css_track_element(w, name, html + at, html + end, closing, self_closing);
                continue;
            }
        }
        if (skip[0]) { pos++; continue; }
        uint32_t cp;
        size_t n = html[pos] == '&' ? entity(html + pos, len - pos, &cp) : 0;
        if (!n) n = utf8(html + pos, len - pos, &cp);
        if (!n) { err = ESP_ERR_INVALID_RESPONSE; goto fail; }
        size_t stored = emit_stored(w, cp);
        err = emit(w, cp);
        if (err == ESP_OK && !blank_cp(cp))
            err = position_checkpoint(w, stored, w->text.len - glyph_bytes(cp));
        if (err != ESP_OK) goto fail;
        pos += n;
    }
    if (w->note.depth && w->note.matched) w->text.note_kind = HTML_NOTE_NONE;
    finish_link(w);
    err = finish_block(w);
    if (err == ESP_OK) err = position_checkpoint(w, w->stored_len, w->text.len);
    if (err == ESP_OK) err = reserve_text(w, 0);
    if (err != ESP_OK) goto fail;
    w->text.utf8[w->text.len] = 0;
    *out = w->text;
    free(w);
    return ESP_OK;
fail:
    html_text_free(&w->text);
    free(w);
    return err;
}

esp_err_t html_to_blocks_with_css_target(const char *html, size_t len, const char *css, size_t css_len,
                                        const char *anchor, size_t source_offset, size_t *anchor_offset,
                                        html_note_image_probe_fn probe, void *probe_ctx, html_text_t *out) {
    return html_to_blocks_with_toc(html, len, css, css_len, anchor, source_offset, anchor_offset,
                                  probe, probe_ctx, NULL, 0, out);
}

esp_err_t html_to_blocks_with_css_anchor(const char* html, size_t len,
                                          const char* css, size_t css_len,
                                          const char* anchor, size_t* anchor_offset,
                                          html_text_t* out) {
    return html_to_blocks_with_css_target(html, len, css, css_len,
                                           anchor, SIZE_MAX, anchor_offset, NULL, NULL, out);
}

esp_err_t html_to_blocks_with_css(const char* html, size_t len,
                                   const char* css, size_t css_len, html_text_t* out) {
    return html_to_blocks_with_css_anchor(html, len, css, css_len, NULL, NULL, out);
}

esp_err_t html_to_blocks(const char* html, size_t len, html_text_t* out) {
    return html_to_blocks_with_css(html, len, NULL, 0, out);
}
