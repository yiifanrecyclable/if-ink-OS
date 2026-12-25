/* SPDX-License-Identifier: Apache-2.0
 * 中文：在顶部预览首页横幅，原位选择图片或调整文字，确认后保存草稿。
 * English: Preview a Home banner at the top, edit the image or text in place, and save on confirmation.
 */
#include "file_thumbnail.h"
#include "file_thumbnail_ui.h"

#ifndef PICO_HOST_SIMULATOR
#define banner_image_stat stat
#else
#define banner_image_stat lstat
#endif

enum {
    BANNER_PREVIEW_BOTTOM = UI_STATUS_HEIGHT + UI_HOME_MODULE_HEIGHT,
    BANNER_TOOLBAR_Y = BANNER_PREVIEW_BOTTOM + 4,
    BANNER_BODY_TOP = BANNER_PREVIEW_BOTTOM + 88,
    BANNER_NOTES_TOP = UI_NAV_PAGER_TOP - 70,
    BANNER_PICK_COLUMNS = 2, BANNER_PICK_ROWS = 3,
    BANNER_PICK_ITEMS = BANNER_PICK_COLUMNS * BANNER_PICK_ROWS,
    BANNER_TEXT_ROW_HEIGHT = 88,
    BANNER_ICON_SIZE = 62, BANNER_ICON_GAP = 10, BANNER_CONTROL_RADIUS = 25,
    BANNER_TEXT_MOVE = 8, BANNER_SIZE_STEP = 2,
};
typedef struct {
    char path[CONTENT_BANNER_IMAGE_BYTES];
    uint8_t *thumbnail;
    unsigned width, height;
} banner_pick_item_t;
static banner_pick_item_t s_banner_items[BANNER_PICK_ITEMS];
static int s_banner_image_page, s_banner_image_total, s_banner_image_count;
static int s_banner_thumb_next;
static int64_t s_banner_thumb_next_ms;
static bool s_banner_thumb_row_changed, s_banner_text_tab;
static EpdRect s_banner_thumb_area;

static bool banner_picker_page(void) { return s_page == SETTINGS_HOME_QUOTE && !s_banner_text_tab; }
static EpdRect banner_image_cell(int index) {
    const int width = 612 / BANNER_PICK_COLUMNS;
    const int height = (BANNER_NOTES_TOP - 36 - BANNER_BODY_TOP) / BANNER_PICK_ROWS;
    return (EpdRect){36 + index % BANNER_PICK_COLUMNS * width,
        BANNER_BODY_TOP + index / BANNER_PICK_COLUMNS * height, width, height};
}
static void banner_picker_clear(void) {
    for (int i = 0; i < BANNER_PICK_ITEMS; ++i) {
        free(s_banner_items[i].thumbnail);
        s_banner_items[i] = (banner_pick_item_t){0};
    }
    s_banner_image_count = s_banner_image_total = s_banner_thumb_next = 0;
    s_banner_thumb_next_ms = 0;
    s_banner_thumb_row_changed = false;
    s_banner_thumb_area = (EpdRect){0};
}
static int banner_image_pages(void) {
    return s_banner_image_total ? 1 + (s_banner_image_total - 1) / BANNER_PICK_ITEMS : 1;
}
static void banner_image_add(const char *path) {
    int index = s_banner_image_total++;
    if (index < s_banner_image_page * BANNER_PICK_ITEMS || s_banner_image_count >= BANNER_PICK_ITEMS) return;
    banner_pick_item_t *item = &s_banner_items[s_banner_image_count++];
    strlcpy(item->path, path, sizeof(item->path));
}
static void banner_image_scan(void) {
    banner_picker_clear();
    banner_image_add("");
    struct stat st;
    const char *directory = PICO_BANNER_PATH;
    if (banner_image_stat(directory, &st) || !S_ISDIR(st.st_mode)) directory = PICO_BANNER_LEGACY_PATH;
    DIR *dir = opendir(directory);
    if (!dir) return;
    struct dirent *entry;
    while ((entry = readdir(dir))) {
        if (entry->d_name[0] == '.') continue;
        char path[CONTENT_BANNER_IMAGE_BYTES];
        int size = ui_snprintf(path, sizeof(path), "%s/%s", directory, entry->d_name);
        if (size < 0 || size >= (int)sizeof(path) || !ui_banner_image_candidate(path)) continue;
        banner_image_add(path);
    }
    closedir(dir);
}
static void banner_picker_open(void) {
    s_banner_image_page = 0;
    banner_image_scan();
}

static void banner_picker_draw_cell(uint8_t *fb, int index) {
    const banner_pick_item_t *item = &s_banner_items[index];
    EpdRect cell = banner_image_cell(index);
    int text_height = ui_text_line_height(UI_TEXT_CAPTION);
    unsigned width, height;
    book_cover_fit_size(UI_LOCK_WIDTH, UI_HOME_MODULE_HEIGHT, cell.width - 16,
                        cell.height - text_height - 16, &width, &height);
    EpdRect box = {cell.x + (cell.width - (int)width) / 2, cell.y + 7, (int)width, (int)height};
    bool none = !item->path[0];
    if (none) {
        ui_text_vc(fb, box.x + box.width / 2, box.y + box.height / 2,
                   UI_TEXT_BODY, UI_MSG("无"), EPD_DRAW_ALIGN_CENTER, false);
    } else {
        if (!file_thumbnail_draw(fb, box, item->thumbnail, item->width, item->height))
            ui_draw_icon(fb, box.x + box.width / 2, box.y + box.height / 2, 52, UI_ICON_IMAGE, 0x88);
        const char *name = strrchr(item->path, '/') + 1;
        int px = ui_text_effective_px(UI_TEXT_CAPTION);
        ui_text_title_line(fb, (EpdRect){box.x, box.y + box.height + 4, box.width, text_height},
                           px, name, UI_GRAY_WHITE);
    }
    bool selected = none ? !s_banner_draft.mode :
        s_banner_draft.mode && !strcasecmp(item->path, s_banner_draft.image);
    epd_draw_rect(box, selected ? UI_GRAY_BLACK : UI_GRAY_ITEM_LINE, fb);
    if (selected) {
        for (int inset = 1; inset <= 3; ++inset)
            epd_draw_rect(ui_inset_rect(box, -inset), UI_GRAY_BLACK, fb);
    }
}

// 每次空闲只解码一张，整行齐备后再局部刷新。/ Decode one image per idle tick and refresh each completed row.
static app_redraw_t banner_picker_tick(app_ctx_t *ctx) {
    if (s_banner_thumb_next >= s_banner_image_count || ctx->now_ms < s_banner_thumb_next_ms ||
        ctx->pressed || ctx->released || ctx->consumed || (ctx->touch && ctx->touch->touched)) return APP_REDRAW_NONE;
    const int index = s_banner_thumb_next++;
    const int first = index - index % BANNER_PICK_COLUMNS;
    banner_pick_item_t *item = &s_banner_items[index];
    if (item->path[0]) {
        item->thumbnail = heap_caps_malloc(FILE_THUMB_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (item->thumbnail && file_thumbnail_load_banner(item->path, item->thumbnail, &item->width, &item->height))
            s_banner_thumb_row_changed = true;
        else {
            free(item->thumbnail);
            item->thumbnail = NULL;
        }
        s_banner_thumb_next_ms = esp_timer_get_time() / 1000 + 120;
    }
    if ((s_banner_thumb_next < first + BANNER_PICK_COLUMNS && s_banner_thumb_next < s_banner_image_count) ||
        !s_banner_thumb_row_changed) return APP_REDRAW_NONE;
    s_banner_thumb_row_changed = false;
    EpdRect row = banner_image_cell(first);
    row.width *= BANNER_PICK_COLUMNS;
    s_banner_thumb_area = row;
    epd_fill_rect(row, UI_GRAY_WHITE, ctx->fb);
    for (int i = first; i < s_banner_thumb_next; ++i) banner_picker_draw_cell(ctx->fb, i);
    return APP_REDRAW_AREA;
}

static app_redraw_t banner_image_turn(int direction) {
    int page = s_banner_image_page + direction;
    if (page < 0 || page >= banner_image_pages()) return APP_REDRAW_NONE;
    s_banner_image_page = page;
    banner_image_scan();
    if (s_banner_image_page >= banner_image_pages()) {
        s_banner_image_page = banner_image_pages() - 1;
        banner_image_scan();
    }
    return APP_REDRAW_PAGE;
}

static EpdRect banner_tab_rect(int i) { return (EpdRect){36 + 132 * i, BANNER_TOOLBAR_Y + 7, 132, 60}; }
static EpdRect banner_action_rect(bool save) { return (EpdRect){save ? 576 : 496, BANNER_TOOLBAR_Y, 72, 74}; }
static EpdRect banner_text_row(int i) { return (EpdRect){36, BANNER_BODY_TOP + i * BANNER_TEXT_ROW_HEIGHT, 612, BANNER_TEXT_ROW_HEIGHT}; }
static EpdRect banner_text_icon(int row, int from_right) {
    EpdRect line = banner_text_row(row);
    return (EpdRect){648 - BANNER_ICON_SIZE - from_right * (BANNER_ICON_SIZE + BANNER_ICON_GAP),
                     line.y + (line.height - BANNER_ICON_SIZE) / 2, BANNER_ICON_SIZE, BANNER_ICON_SIZE};
}
static EpdRect banner_text_toggle(int i) {
    EpdRect line = banner_text_row(0);
    return (EpdRect){432 + 108 * i, line.y + (line.height - 56) / 2, 108, 56};
}

static void banner_draw_pair(uint8_t *fb, EpdRect left, EpdRect right,
                             const char *const labels[2], bool active_right) {
    EpdRect track = ui_rect_union(left, right);
    ui_fill_round_rect(fb, track, track.height / 2, 0xd0);
    ui_draw_round_rect(fb, track, track.height / 2, 0x90);
    for (int i = 0; i < 2; ++i) {
        EpdRect r = i ? right : left;
        bool active = (i != 0) == active_right;
        if (active) {
            EpdRect inside = ui_inset_rect(r, 4);
            ui_fill_round_rect(fb, inside, inside.height / 2, UI_NAV_ACTIVE_GRAY);
        }
        int px = ui_text_fit_px(UI_TEXT_BODY, labels[i], r.width - 16, r.height - 10);
        ui_text_fixed_vc_gray(fb, r.x + r.width / 2, r.y + r.height / 2, px, labels[i],
                              EPD_DRAW_ALIGN_CENTER, active ? 15 : 0, active ? UI_NAV_ACTIVE_GRAY >> 4 : 13);
    }
}

static void banner_editor_badge(uint8_t *fb) {
    const int right = UI_LOCK_WIDTH - 16, cy = BANNER_PREVIEW_BOTTOM - 24, px = 30;
    char label[24];
    ui_snprintf(label, sizeof(label), "%c %s", s_banner_slot ? 'B' : 'A', ui_message(UI_MSG("预览")));
    const int width = ui_text_fixed_width_px(px, label);
    int sum = 0;
    for (int y = cy - 10; y <= cy + 10; y += 5)
        for (int i = 0; i < 5; ++i)
            sum += ui_read_pixel(fb, right - width * (2 * i + 1) / 10, y);
    const uint8_t background = (uint8_t)((sum + 12) / 25);
    const uint8_t foreground = background >= 13 ? 9 : background >= 8 ? 3 : 14;
    ui_text_fixed_vc_gray(fb, right, cy, px, label, EPD_DRAW_ALIGN_RIGHT, foreground, background);
}

static void banner_toolbar_draw(uint8_t *fb) {
    const char *const labels[] = {UI_MSG("背景"), UI_MSG("文字")};
    banner_draw_pair(fb, banner_tab_rect(0), banner_tab_rect(1), labels, s_banner_text_tab);
    ui_nav_close_in(fb, banner_action_rect(false));
    EpdRect save = banner_action_rect(true);
    const int x = save.x + save.width / 2, y = save.y + save.height / 2;
    for (int offset = -1; offset <= 1; ++offset) {
        epd_draw_line(x - 12, y + offset, x - 4, y + 8 + offset, UI_GRAY_BLACK, fb);
        epd_draw_line(x - 4, y + 8 + offset, x + 13, y - 10 + offset, UI_GRAY_BLACK, fb);
    }
    ui_hairline(fb, BANNER_BODY_TOP - 5, 36, 612, UI_GRAY_ITEM_LINE);
}

static void banner_text_value(uint8_t *fb, EpdRect line, const char *value) {
    char caption[CONTENT_HOME_QUOTE_BYTES];
    strlcpy(caption, ui_message(value), sizeof(caption));
    for (char *c = caption; *c; ++c) if (*c == '\n') *c = ' ';
    const int px = ui_text_effective_px(UI_TEXT_CAPTION);
    while (*caption && ui_text_fixed_width_px(px, caption) > 280) {
        size_t len = strlen(caption) - 1;
        while (len && ((unsigned char)caption[len] & 0xc0) == 0x80) --len;
        caption[len] = 0;
    }
    const int y = line.y + line.height / 2;
    ui_text_vc(fb, 620, y, UI_TEXT_CAPTION, caption, EPD_DRAW_ALIGN_RIGHT, false);
    epd_draw_line(635, y - 6, 642, y, UI_GRAY_SECTION_LINE, fb);
    epd_draw_line(642, y, 635, y + 6, UI_GRAY_SECTION_LINE, fb);
}

static void banner_alignment_draw(uint8_t *fb, int option) {
    EpdRect r = banner_text_icon(4, 3 - option);
    bool selected = s_banner_draft.align == option;
    if (selected) epd_fill_rect(r, UI_NAV_ACTIVE_GRAY, fb);
    epd_draw_rect(r, selected ? UI_NAV_ACTIVE_GRAY : UI_GRAY_ITEM_LINE, fb);
    int cx = r.x + r.width / 2, cy = r.y + r.height / 2;
    static const int lengths[] = {40, 24, 32};
    for (int row = 0; row < 3; ++row) {
        int width = option == CONTENT_QUOTE_JUSTIFY ? 40 : lengths[row];
        int x = option == CONTENT_QUOTE_LEFT ? cx - 20 : option == CONTENT_QUOTE_RIGHT ? cx + 20 - width : cx - width / 2;
        epd_fill_rect((EpdRect){x, cy - 16 + row * 14, width, 4}, selected ? UI_GRAY_WHITE : 0x38, fb);
    }
}

static void banner_position_draw(uint8_t *fb, int option) {
    EpdRect r = banner_text_icon(5, 2 - option);
    const int x = r.x + r.width / 2, y = r.y + r.height / 2;
    epd_draw_circle(x, y, BANNER_CONTROL_RADIUS, UI_GRAY_ITEM_LINE, fb);
    if (option == 1) {
        epd_fill_rect((EpdRect){x - 16, y - 2, 32, 5}, UI_GRAY_SECTION_LINE, fb);
        return;
    }
    int head = option == 0 ? y - 14 : y + 14;
    int tail = option == 0 ? y + 14 : y - 14;
    epd_fill_rect((EpdRect){x - 1, y - 14, 3, 29}, UI_GRAY_SECTION_LINE, fb);
    for (int offset = -1; offset <= 1; ++offset) {
        epd_draw_line(x - 10, head + (tail - head) / 3 + offset, x, head + offset, UI_GRAY_SECTION_LINE, fb);
        epd_draw_line(x, head + offset, x + 10, head + (tail - head) / 3 + offset, UI_GRAY_SECTION_LINE, fb);
    }
}

static void banner_size_draw(uint8_t *fb, int y) {
    char size[16];
    ui_snprintf(size, sizeof(size), "%u", (unsigned)s_banner_draft.quote_px);
    ui_text_vc(fb, 540, y, UI_TEXT_BODY, size, EPD_DRAW_ALIGN_CENTER, false);
    for (int plus = 0; plus < 2; ++plus) {
        EpdRect r = banner_text_icon(3, plus ? 0 : 2);
        int x = r.x + r.width / 2;
        epd_draw_circle(x, y, BANNER_CONTROL_RADIUS, UI_GRAY_ITEM_LINE, fb);
        epd_fill_rect((EpdRect){x - 10, y - 1, 20, 3}, UI_GRAY_SECTION_LINE, fb);
        if (plus) epd_fill_rect((EpdRect){x - 1, y - 10, 3, 20}, UI_GRAY_SECTION_LINE, fb);
    }
}

static void banner_text_tab_draw(uint8_t *fb) {
    static const char *const labels[] = {UI_MSG("显示文字"), UI_MSG("编辑文字"), UI_MSG("字体"),
        UI_MSG("字号"), UI_MSG("水平对齐"), UI_MSG("上下位置")};
    int count = s_banner_draft.show_text ? 6 : 1;
    for (int i = 0; i < count; ++i) {
        EpdRect line = banner_text_row(i);
        if (i) ui_hairline(fb, line.y, line.x, line.width, UI_GRAY_ITEM_LINE);
        int px = ui_text_fit_px(UI_TEXT_BODY, labels[i], 300, line.height - 10);
        ui_text_fixed_vc(fb, line.x, line.y + line.height / 2, px, labels[i], EPD_DRAW_ALIGN_LEFT, false);
    }
    const char *const choices[] = {UI_MSG("开启"), UI_MSG("关闭")};
    banner_draw_pair(fb, banner_text_toggle(0), banner_text_toggle(1), choices, !s_banner_draft.show_text);
    if (!s_banner_draft.show_text) return;
    banner_text_value(fb, banner_text_row(1), s_banner_draft.text[0] ? s_banner_draft.text : UI_MSG("未设置"));
    banner_text_value(fb, banner_text_row(2), s_banner_draft.font[0] ?
                      quote_font_label(s_banner_draft.font) : UI_MSG("跟随系统字体"));
    EpdRect size = banner_text_row(3);
    banner_size_draw(fb, size.y + size.height / 2);
    for (int i = 0; i < 4; ++i) banner_alignment_draw(fb, i);
    for (int i = 0; i < 3; ++i) banner_position_draw(fb, i);
}

static void banner_editor_draw(uint8_t *fb) {
    if (s_quote_preview)
        ui_bitmap_draw(fb, (EpdRect){0, UI_STATUS_HEIGHT, UI_LOCK_WIDTH, UI_HOME_MODULE_HEIGHT}, s_quote_preview);
    else
        ui_text_vc(fb, UI_LOCK_WIDTH / 2, UI_STATUS_HEIGHT + UI_HOME_MODULE_HEIGHT / 2,
                   UI_TEXT_BODY, UI_MSG("预览暂不可用"), EPD_DRAW_ALIGN_CENTER, false);
    banner_editor_badge(fb);
    epd_fill_rect((EpdRect){0, BANNER_PREVIEW_BOTTOM, UI_LOCK_WIDTH, 2}, UI_GRAY_SECTION_LINE, fb);
    banner_toolbar_draw(fb);
    if (s_banner_text_tab) {
        banner_text_tab_draw(fb);
    } else {
        for (int i = 0; i < s_banner_image_count; ++i) banner_picker_draw_cell(fb, i);
        const char *const notes[] = {
            UI_MSG("请将背景图文件存放在 pictures/banner pic 中"),
            UI_MSG("图片比例需在 3:2 至 3:1 之间。"),
        };
        for (int i = 0; i < 2; ++i) {
            int px = ui_text_fit_px(UI_TEXT_CAPTION, notes[i], 612, 30);
            ui_text_fixed_vc_gray(fb, 36, BANNER_NOTES_TOP + 17 + 32 * i, px, notes[i],
                                  EPD_DRAW_ALIGN_LEFT, 6, UI_INK_WHITE);
        }
        ui_nav_draw_pager(fb, s_banner_image_total, UI_MSG("项"), s_banner_image_page, banner_image_pages());
    }
    if (s_notice[0]) {
        int y = s_banner_text_tab ? UI_NAV_TOP - 46 : BANNER_NOTES_TOP - 17;
        int px = ui_text_fit_px(UI_TEXT_CAPTION, s_notice, 612, 36);
        ui_text_fixed_vc(fb, 36, y, px, s_notice, EPD_DRAW_ALIGN_LEFT, false);
    }
    ui_nav_draw(fb, 0);
}

static app_redraw_t banner_editor_cancel(app_ctx_t *ctx) {
    if (s_banner_from_home) {
        ui_nav_request(ctx, 0);
        return APP_REDRAW_NONE;
    }
    quote_preview_clear();
    s_page = SETTINGS_MAIN;
    return APP_REDRAW_PAGE;
}

static app_redraw_t banner_background_tap(const ui_gesture_event_t *ev) {
    for (int direction = -1; direction <= 1; direction += 2)
        if (settings_tapped(ui_nav_pager_rect(direction), ev)) return banner_image_turn(direction);
    for (int i = 0; i < s_banner_image_count; ++i) {
        if (!settings_tapped(banner_image_cell(i), ev)) continue;
        content_banner_config_t next = s_banner_draft;
        const char *path = s_banner_items[i].path;
        next.mode = path[0] != 0;
        if (next.mode && !ui_banner_image_candidate(path)) {
            strlcpy(s_notice, UI_MSG("图片无法读取，请重新选择"), sizeof(s_notice));
            return APP_REDRAW_PAGE;
        }
        if (next.mode) strlcpy(next.image, path, sizeof(next.image));
        if (next.mode == s_banner_draft.mode && !strcmp(next.image, s_banner_draft.image) && s_quote_preview)
            return APP_REDRAW_NONE;
        (void)banner_preview_apply(&next, false);
        return APP_REDRAW_PAGE;
    }
    return APP_REDRAW_NONE;
}
static app_redraw_t banner_text_tap(const ui_gesture_event_t *ev) {
    content_banner_config_t next = s_banner_draft;
    for (int i = 0; i < 2; ++i) {
        if (!settings_tapped(banner_text_toggle(i), ev)) continue;
        if (next.show_text == (i == 0)) return APP_REDRAW_NONE;
        next.show_text = i == 0;
        (void)banner_preview_apply(&next, false);
        return APP_REDRAW_PAGE;
    }
    if (!next.show_text) return APP_REDRAW_NONE;
    if (settings_tapped(banner_text_row(1), ev)) { home_quote_editor_open(); return APP_REDRAW_PAGE; }
    if (settings_tapped(banner_text_row(2), ev)) { quote_font_picker_open(); return APP_REDRAW_PAGE; }
    for (int i = 0; i < 2; ++i) {
        if (!settings_tapped(banner_text_icon(3, i ? 0 : 2), ev)) continue;
        int px = next.quote_px + (i ? BANNER_SIZE_STEP : -BANNER_SIZE_STEP);
        if (px < CONTENT_QUOTE_SIZE_MIN) px = CONTENT_QUOTE_SIZE_MIN;
        if (px > CONTENT_QUOTE_SIZE_MAX) px = CONTENT_QUOTE_SIZE_MAX;
        if (px == next.quote_px) return APP_REDRAW_NONE;
        next.quote_px = px;
        (void)banner_preview_apply(&next, i != 0);
        return APP_REDRAW_PAGE;
    }
    for (int i = 0; i < 4; ++i) {
        if (!settings_tapped(banner_text_icon(4, 3 - i), ev)) continue;
        if (next.align == i) return APP_REDRAW_NONE;
        next.align = i;
        (void)banner_preview_apply(&next, true);
        return APP_REDRAW_PAGE;
    }
    for (int i = 0; i < 3; ++i) {
        if (!settings_tapped(banner_text_icon(5, 2 - i), ev)) continue;
        if (i == 1) {
            next.valign = CONTENT_QUOTE_VCENTER;
            next.text_y = CONTENT_BANNER_TEXT_AUTO;
        } else {
            int current = ui_banner_text_y(&s_banner_draft);
            int y = current + (i == 0 ? -BANNER_TEXT_MOVE : BANNER_TEXT_MOVE);
            next.text_y = y < 0 ? 0 : y > CONTENT_BANNER_TEXT_MAX ? CONTENT_BANNER_TEXT_MAX : y;
            if (ui_banner_text_y(&next) == current) return APP_REDRAW_NONE;
        }
        (void)banner_preview_apply(&next, true);
        return APP_REDRAW_PAGE;
    }
    return APP_REDRAW_NONE;
}
static app_redraw_t banner_editor_gesture(app_ctx_t *ctx, const ui_gesture_event_t *ev) {
    if (ev->type != UI_GESTURE_TAP) return APP_REDRAW_NONE;
    int nav = ui_nav_hit(ev->x0, ev->y0);
    if (nav >= 0 && nav == ui_nav_hit(ev->x, ev->y)) { ui_nav_request(ctx, nav); return APP_REDRAW_NONE; }
    if (settings_tapped(banner_action_rect(false), ev)) return banner_editor_cancel(ctx);
    if (settings_tapped(banner_action_rect(true), ev)) {
        if (!banner_preview_apply(&s_banner_draft, true)) return APP_REDRAW_PAGE;
        if (content_widget_banner_save(s_banner_slot, &s_banner_draft) != ESP_OK) {
            strlcpy(s_notice, UI_MSG("保存失败，请重试"), sizeof(s_notice));
            return APP_REDRAW_PAGE;
        }
        s_quote_committed = true;
        ui_nav_request(ctx, 0);
        return APP_REDRAW_NONE;
    }
    for (int i = 0; i < 2; ++i) {
        if (!settings_tapped(banner_tab_rect(i), ev)) continue;
        if (s_banner_text_tab == (i == 1)) return APP_REDRAW_NONE;
        s_banner_text_tab = i == 1;
        if (!s_banner_text_tab && !s_banner_image_count) banner_image_scan();
        if (s_banner_draft_ready) s_notice[0] = 0;
        return APP_REDRAW_PAGE;
    }
    return s_banner_text_tab ? banner_text_tap(ev) : banner_background_tap(ev);
}
