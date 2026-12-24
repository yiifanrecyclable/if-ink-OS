/*
 * SPDX-License-Identifier: Apache-2.0
 *
 * 中文：书籍前导页与重读确认，由 app_book.c 持有；沿用读者进度和共享封面缓存。
 * English: Reader-owned book intro and restart confirmation, using existing progress and shared cover caches.
 */
static struct {
    char path[BOOK_STORE_PATH_MAX], title[128], author[128];
    uint64_t card;
    uint32_t size, seconds;
    time_t modified;
    unsigned width, height, bookmarks, excerpts;
    uint8_t *cover;
    book_progress_t progress;
    bool has_position, from_home, confirm, cover_pending, details_pending, metadata_pending, counts_known, time_known;
} s_intro;

static int64_t s_book_time_retry_ms;

typedef struct {
    uint32_t size, seconds;
    char path[BOOK_STORE_PATH_MAX];
} book_time_record_t;

static bool book_intro_eligible(const char *path) {
    const char *ext = strrchr(path, '.');
    return ext && (!strcasecmp(ext, ".epub") || !strcasecmp(ext, ".txt"));
}

static void book_time_key(const char *path, char key[11]) {
    shelf_hidden_key(path, key);
    key[0] = 'd';
}

static esp_err_t book_time_read(records_handle_t h, const char *key, const char *path,
                                book_time_record_t *record) {
    size_t len = sizeof(*record);
    esp_err_t err = records_get_blob(h, key, record, &len);
    if (err != ESP_OK) return err;
    if (len != sizeof(*record) || !memchr(record->path, 0, sizeof(record->path)) ||
        strcmp(record->path, path)) return ESP_ERR_INVALID_RESPONSE;
    return ESP_OK;
}

static esp_err_t book_time_load(const char *path, uint32_t size, uint32_t *seconds) {
    *seconds = 0;
    if (!record_store_ready()) return ESP_ERR_INVALID_STATE;
    records_handle_t h;
    esp_err_t err = records_open("rp_ticket", NVS_READONLY, &h);
    if (err != ESP_OK) return err;
    char key[11];
    book_time_key(path, key);
    book_time_record_t record;
    err = book_time_read(h, key, path, &record);
    records_close(h);
    if (err == ESP_OK && record.size == size) *seconds = record.seconds;
    return err == ESP_ERR_NVS_NOT_FOUND ? ESP_OK : err;
}

static void book_time_checkpoint(void) {
    const uint32_t elapsed = s_session_read_ms / 1000;
    if (!s_book_time_active || elapsed == s_book_time_checkpoint || !s_active_progress) return;
    record_store_lock();
    if (pending_source_status(s_active_progress, NULL) == PROGRESS_SOURCE_MATCH) {
        records_handle_t h;
        esp_err_t err = records_open("rp_ticket", NVS_READWRITE, &h);
        if (err == ESP_OK) {
            char key[11];
            book_time_key(s_path, key);
            book_time_record_t record;
            err = book_time_read(h, key, s_path, &record);
            if (err == ESP_ERR_NVS_NOT_FOUND || (err == ESP_OK && record.size != s_file_size)) {
                record = (book_time_record_t){.size = s_file_size};
                copy_text(record.path, sizeof(record.path), s_path);
                err = ESP_OK;
            }
            uint64_t total = (uint64_t)s_book_time_base + elapsed;
            // 重试写绝对时长，避免 TF 卡在确认回读之前断开时重复累计。
            // Retry an absolute total so losing the card before readback cannot add time twice.
            if (err == ESP_OK && total > record.seconds) {
                record.seconds = total > UINT32_MAX ? UINT32_MAX : (uint32_t)total;
                err = records_set_blob(h, key, &record, sizeof(record));
                if (err == ESP_OK) err = records_commit(h);
            }
            if (err == ESP_OK) s_book_time_checkpoint = elapsed;
            records_close(h);
        }
    }
    record_store_unlock();
}

static bool book_intro_commit_restart(pending_progress_t *pending) {
    // 先打开书并排完首页，再单独提交位置。失败时原待保存进度仍可重试。
    // Lay out the first page before committing its position. A failed commit leaves old pending progress available.
    book_progress_t position = reader_progress_at_page();
    record_store_lock();
    const unsigned before = progress_kv_revision();
    bool ok = pending_source_status(pending, NULL) == PROGRESS_SOURCE_MATCH &&
              book_progress_restart(pending->path, &position, &position.last_open_s) == ESP_OK;
    if (ok) {
        pending->value = pending->saved = position;
        pending->dirty = pending->progress_saved = pending->saved_known = true;
        const unsigned after = progress_kv_revision();
        book_progress_snapshot_note(pending->path, &position, before, after);
        book_recent_index_note(pending->path, &position, before, after);
        s_shelf_progress_valid = false;
    }
    record_store_unlock();
    return ok;
}

static void book_intro_clear(void) {
    free(s_intro.cover);
    memset(&s_intro, 0, sizeof(s_intro));
}

enum {
    BOOK_INTRO_COVER_TOP = 134,
    BOOK_INTRO_COVER_WIDTH = BOOK_COVER_INTRO_W,
    BOOK_INTRO_COVER_HEIGHT = BOOK_COVER_INTRO_H,
    BOOK_INTRO_TITLE_Y = BOOK_INTRO_COVER_TOP + BOOK_INTRO_COVER_HEIGHT + 54,
    BOOK_INTRO_COUNTS_Y = BOOK_INTRO_TITLE_Y + 267,
};

static void book_intro_draw_cover(uint8_t *fb);
static void draw_book_intro_details(uint8_t *fb);

static bool book_intro_source_matches(void) {
    struct stat st;
    return s_intro.card == progress_card_id(s_intro.path) && !stat(s_intro.path, &st) &&
           S_ISREG(st.st_mode) && st.st_size == s_intro.size && st.st_mtime == s_intro.modified;
}

static bool book_intro_cover(book_cover_size_t size, bool allow_decode) {
    uint8_t *pixels = heap_caps_malloc(book_cover_capacity(size), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!pixels) return false;
    unsigned width, height;
    if (!book_cover_load_fitted_gray(s_intro.path, s_intro.title, s_intro.author, size,
                                     pixels, allow_decode, NULL, &width, &height) ||
        !book_intro_source_matches()) {
        free(pixels);
        return false;
    }
    free(s_intro.cover);
    s_intro.cover = pixels;
    s_intro.width = width;
    s_intro.height = height;
    return true;
}

static void book_intro_cached_cover(bool shelf_grid) {
    s_intro.cover_pending = !book_intro_cover(BOOK_COVER_INTRO, false);
    if (!s_intro.cover_pending) return;
    const book_cover_size_t first = shelf_grid && shelf_grid_side() == 3 ? BOOK_COVER_SMALL : BOOK_COVER_LARGE;
    if (!book_intro_cover(first, false))
        (void)book_intro_cover(first == BOOK_COVER_SMALL ? BOOK_COVER_LARGE : BOOK_COVER_SMALL, false);
}

static bool book_intro_begin(const char *path, const shelf_entry_t *entry, bool from_home) {
    book_intro_clear();
    struct stat st;
    const uint64_t card = progress_card_id(path);
    if (!card || stat(path, &st) || !S_ISREG(st.st_mode) || st.st_size < 0 ||
        (uint64_t)st.st_size > UINT32_MAX) {
        copy_text(s_message, sizeof(s_message), UI_MSG("文件不可读，请检查 TF 卡和书籍文件"));
        return false;
    }
    s_intro.card = card;
    s_intro.size = (uint32_t)st.st_size;
    s_intro.modified = st.st_mtime;
    s_intro.from_home = from_home;
    copy_text(s_intro.path, sizeof(s_intro.path), path);
    if (entry) {
        copy_text(s_intro.title, sizeof(s_intro.title), entry->name);
        copy_text(s_intro.author, sizeof(s_intro.author), entry->author);
    } else if (!book_title_display(path, s_intro.title, sizeof(s_intro.title))) {
        const char *filename = strrchr(path, '/');
        clean_filename(s_intro.title, sizeof(s_intro.title), filename ? filename + 1 : path);
    }
    if (pending_restore(path, s_intro.size, &s_intro.progress) ||
        book_progress_load(path, s_intro.size, &s_intro.progress)) {
        s_intro.has_position = true;
    }
    const char *ext = strrchr(path, '.');
    const bool epub = ext && !strcasecmp(ext, ".epub");
    if (epub) {
        char title[sizeof(s_intro.title)];
        char author[sizeof(s_intro.author)];
        if (book_epub_metadata_cached(path, title, sizeof(title), author, sizeof(author)) == ESP_OK) {
            (void)book_title_resolve(path, title, s_intro.title, sizeof(s_intro.title));
            copy_text(s_intro.author, sizeof(s_intro.author), author);
        } else s_intro.metadata_pending = true;
    }
    // 首帧只查已有缩略图；解包和解码留到界面显示后。
    // Probe only existing thumbnails for the first frame; extract and decode after the page appears.
    book_intro_cached_cover(entry && !app_settings_shelf_list());
    s_intro.details_pending = true;
    s_message[0] = 0;
    s_view = BOOK_INTRO;
    return true;
}

static app_redraw_t book_intro_tick(app_ctx_t *ctx) {
    if (s_intro.confirm || (!s_intro.cover_pending && !s_intro.details_pending) || ctx->consumed ||
        ctx->pressed || ctx->released || (ctx->touch && ctx->touch->touched)) return APP_REDRAW_NONE;
    if (!book_intro_source_matches()) {
        s_intro.cover_pending = s_intro.details_pending = false;
        return APP_REDRAW_NONE;
    }
    if (s_intro.cover_pending) {
        s_intro.cover_pending = false;
        if (book_intro_cover(BOOK_COVER_INTRO, true)) {
            s_area = (EpdRect){0, BOOK_INTRO_COVER_TOP, UI_LOCK_WIDTH, BOOK_INTRO_COVER_HEIGHT + 16};
            lock_draw();
            epd_fill_rect(s_area, UI_GRAY_WHITE, ctx->fb);
            book_intro_draw_cover(ctx->fb);
            unlock_draw();
            return APP_REDRAW_AREA;
        }
    }
    s_intro.details_pending = false;
    if (s_intro.metadata_pending) {
        s_intro.metadata_pending = false;
        char title[sizeof(s_intro.title)];
        if (book_epub_metadata(s_intro.path, title, sizeof(title), s_intro.author, sizeof(s_intro.author)) == ESP_OK)
            (void)book_title_resolve(s_intro.path, title, s_intro.title, sizeof(s_intro.title));
    }
    s_intro.time_known = book_time_load(s_intro.path, s_intro.size, &s_intro.seconds) == ESP_OK;
    records_handle_t h;
    if (records_open("rp_marks", NVS_READONLY, &h) == ESP_OK) {
        reader_bookmarks_t *marks = malloc(sizeof(*marks));
        if (marks) {
            esp_err_t err = bookmark_read_for(h, marks, s_intro.path, s_intro.size);
            s_intro.counts_known = err == ESP_OK || err == ESP_ERR_NOT_FOUND || err == ESP_ERR_NVS_NOT_FOUND;
            if (err == ESP_OK) s_intro.bookmarks = marks->count;
            free(marks);
        }
        records_close(h);
    }
    size_t total = 0;
    if (book_excerpt_list(s_intro.path, 0, NULL, 0, &total) == ESP_OK) s_intro.excerpts = (unsigned)total;
    else s_intro.counts_known = false;

    if (!book_intro_source_matches()) {
        s_intro.counts_known = s_intro.time_known = false;
        return APP_REDRAW_NONE;
    }
    const int details_top = BOOK_INTRO_TITLE_Y - 32;
    s_area = (EpdRect){0, details_top, UI_LOCK_WIDTH, BOOK_INTRO_COUNTS_Y + 31 - details_top};
    lock_draw();
    ui_text_set_system_scale(true);
    epd_fill_rect(s_area, UI_GRAY_WHITE, ctx->fb);
    draw_book_intro_details(ctx->fb);
    unlock_draw();
    return APP_REDRAW_AREA;
}

static EpdRect book_intro_button(int index) {
    const int left = 36, gap = 18, side = 164, y = UI_LOCK_HEIGHT - 153;
    const int middle = UI_LOCK_WIDTH - 2 * (left + gap + side);
    if (index == 0) return (EpdRect){left, y, side, 86};
    if (index == 1) return (EpdRect){left + side + gap, y, middle, 86};
    return (EpdRect){UI_LOCK_WIDTH - left - side, y, side, 86};
}

static EpdRect book_intro_confirm_button(bool restart) {
    return (EpdRect){restart ? UI_LOCK_WIDTH / 2 + 9 : 36, UI_LOCK_HEIGHT - 133, 297, 80};
}

static const char *book_intro_button_label(int index) {
    if (ui_i18n_english()) {
        static const char *const labels[] = {"Back", "Continue", "Restart"};
        return labels[index];
    }
    if (index == 0) return UI_MSG("返回");
    if (index == 1) return s_intro.has_position ? UI_MSG("继续阅读") : UI_MSG("开始阅读");
    return UI_MSG("从头阅读");
}

static int book_intro_title_px(void) {
    int px = 32;
    for (int i = 0; i < 3; ++i) {
        const char *label = book_intro_button_label(i);
        int width = book_intro_button(i).width - 20;
        while (px > 16 && ui_text_fixed_width_px(px, label) > width) --px;
    }
    return px;
}

static void book_intro_draw_button(uint8_t *fb, EpdRect rect, const char *label, int px,
                                   bool primary, bool enabled) {
    uint8_t fg = primary ? UI_INK_WHITE : enabled ? UI_INK_BLACK : 9;
    if (primary) ui_fill_round_rect(fb, rect, 18, UI_GRAY_BLACK);
    else if (enabled) ui_draw_round_rect(fb, rect, 18, UI_GRAY_BLACK);
    else ui_fill_round_rect(fb, rect, 18, 0xee);
    ui_text_fixed_vc_gray(fb, rect.x + rect.width / 2, rect.y + rect.height / 2,
                          px, label,
                          EPD_DRAW_ALIGN_CENTER, fg, primary ? UI_INK_BLACK : enabled ? UI_INK_WHITE : 14);
}

static int book_intro_row_inset(int radius, int y, int height) {
    const int edge_y = y < height / 2 ? y : height - 1 - y;
    if (edge_y >= radius) return 0;
    const int dy = radius - edge_y;
    int inset = 0;
    while ((radius - inset) * (radius - inset) + dy * dy > radius * radius) ++inset;
    return inset;
}

static void book_intro_draw_shadow(uint8_t *fb, EpdRect cover, int radius) {
    // 沿用操作卡灰阶，只画封面外露出的阴影。/ Use the action-card ramp, drawing only the visible shadow.
    for (int step = 0; step < UI_NAV_SHADOW_DEPTH; ++step) {
        const int spread = UI_NAV_SHADOW_DEPTH - 1 - step;
        const EpdRect shade = {cover.x + 6 - spread, cover.y + 7 - spread,
                               cover.width + 2 * spread, cover.height + 2 * spread};
        const uint8_t gray = ui_gray_level((uint8_t)(0xff - (0xff - ui_nav_shadow_gray(step)) * 2 / 3));
        for (int row = 0; row < shade.height; ++row) {
            const int y = shade.y + row;
            const int inset = book_intro_row_inset(radius + spread, row, shade.height);
            const int left = shade.x + inset, right = shade.x + shade.width - inset;
            if (y < cover.y || y >= cover.y + cover.height) {
                epd_fill_rect((EpdRect){left, y, right - left, 1}, gray, fb);
            } else {
                const int cover_inset = book_intro_row_inset(radius, y - cover.y, cover.height);
                const int cover_left = cover.x + cover_inset, cover_right = cover.x + cover.width - cover_inset;
                const int left_end = cover_left < right ? cover_left : right;
                const int right_start = cover_right > left ? cover_right : left;
                if (left_end > left)
                    epd_fill_rect((EpdRect){left, y, left_end - left, 1}, gray, fb);
                if (right > right_start)
                    epd_fill_rect((EpdRect){right_start, y, right - right_start, 1}, gray, fb);
            }
        }
    }
}

static void book_intro_draw_cover(uint8_t *fb) {
    unsigned width, height;
    const bool has_cover = s_intro.cover && s_intro.width && s_intro.height;
    if (has_cover && (s_intro.width == BOOK_INTRO_COVER_WIDTH || s_intro.height == BOOK_INTRO_COVER_HEIGHT)) {
        width = s_intro.width;
        height = s_intro.height;
    } else {
        book_cover_fit_size(has_cover ? s_intro.width : BOOK_COVER_W,
                            has_cover ? s_intro.height : BOOK_COVER_H,
                            BOOK_INTRO_COVER_WIDTH, BOOK_INTRO_COVER_HEIGHT, &width, &height);
    }
    EpdRect rect = {(UI_LOCK_WIDTH - (int)width) / 2,
                    BOOK_INTRO_COVER_TOP + (BOOK_INTRO_COVER_HEIGHT - (int)height) / 2,
                    (int)width, (int)height};
    const bool native_size = width == s_intro.width && height == s_intro.height;
    const int radius = ui_book_cover_radius(rect);
    book_intro_draw_shadow(fb, rect, radius);
    for (int y = 0; y < rect.height; ++y) {
        const int inset = book_intro_row_inset(radius, y, rect.height);
        if (has_cover) {
            unsigned source_y = native_size ? (unsigned)y : (unsigned)y * s_intro.height / height;
            const uint8_t *row = s_intro.cover + source_y * s_intro.width;
            for (int x = inset; x < rect.width - inset; ++x) {
                const int left = rect.x + x, top = rect.y + y;
                unsigned source_x = native_size ? (unsigned)x : (unsigned)x * s_intro.width / width;
                epd_draw_pixel(left, top, ui_image_dither_gray(row[source_x], left, top), fb);
            }
        } else {
            epd_fill_rect((EpdRect){rect.x + inset, rect.y + y, rect.width - 2 * inset, 1}, 0xee, fb);
        }
    }
    if (!has_cover) {
        char label[sizeof(s_intro.title)];
        copy_text(label, sizeof(label), s_intro.title);
        fit_text(label, 30, rect.width - 32);
        ui_text_fixed_vc(fb, UI_LOCK_WIDTH / 2, rect.y + rect.height / 2, 30, label,
                         EPD_DRAW_ALIGN_CENTER, false);
    }
    ui_book_cover_outline(fb, rect);
}

static void draw_book_intro_details(uint8_t *fb) {
    const int center = UI_LOCK_WIDTH / 2, right = UI_LOCK_WIDTH - 36;
    char title[sizeof(s_intro.title)], label[128];
    copy_text(title, sizeof(title), s_intro.title);
    const int px = book_intro_title_px();
    fit_fixed_text(title, px, right - 36);
    const int title_y = BOOK_INTRO_TITLE_Y + (s_intro.author[0] ? 0 : 25);
    ui_text_fixed_vc(fb, center, title_y, px, title, EPD_DRAW_ALIGN_CENTER, false);
    if (s_intro.author[0]) {
        copy_text(label, sizeof(label), s_intro.author);
        fit_text(label, 29, right - 36);
        ui_text_fixed_vc_gray(fb, center, BOOK_INTRO_TITLE_Y + 60, 29, label, EPD_DRAW_ALIGN_CENTER, 6, UI_INK_WHITE);
    }
    ui_hairline(fb, BOOK_INTRO_TITLE_Y + 124, 36, right - 36, UI_GRAY_SECTION_LINE);
    if (s_intro.seconds >= 3600) {
        ui_snprintf(label, sizeof(label), UI_MSG("已读 %u 小时 %u 分钟"),
                    (unsigned)(s_intro.seconds / 3600), (unsigned)(s_intro.seconds / 60 % 60));
    } else if (s_intro.seconds) {
        ui_snprintf(label, sizeof(label), UI_MSG("已读 %u 分钟"), (unsigned)(s_intro.seconds / 60));
        if (s_intro.seconds < 60) copy_text(label, sizeof(label), UI_MSG("已读不足 1 分钟"));
    } else {
        const char *status = s_intro.details_pending ? UI_MSG("加载中") :
            s_intro.has_position || !s_intro.time_known ? UI_MSG("阅读时长待累计") : UI_MSG("未开始阅读");
        copy_text(label, sizeof(label), status);
    }
    ui_text_fixed_vc(fb, 36, BOOK_INTRO_TITLE_Y + 175, 32, label, EPD_DRAW_ALIGN_LEFT, false);
    ui_snprintf(label, sizeof(label), "%u%%", (unsigned)s_intro.progress.pct);
    ui_text_fixed_vc(fb, right, BOOK_INTRO_TITLE_Y + 175, 32, label, EPD_DRAW_ALIGN_RIGHT, false);
    ui_draw_progress_ticks(fb, 38, BOOK_INTRO_TITLE_Y + 211, UI_LOCK_WIDTH - 76,
                           s_intro.progress.pct, 100);
    if (s_intro.counts_known) {
        ui_snprintf(label, sizeof(label), UI_MSG("共有 %u 处书签，%u 条摘录"), s_intro.bookmarks, s_intro.excerpts);
    } else {
        copy_text(label, sizeof(label), s_intro.details_pending ? UI_MSG("加载中") : UI_MSG("书签与摘录数量不可用"));
    }
    ui_text_fixed_vc_gray(fb, center, BOOK_INTRO_COUNTS_Y, 28, label, EPD_DRAW_ALIGN_CENTER, 6, UI_INK_WHITE);
}

static void draw_book_intro(uint8_t *fb) {
    const int center = UI_LOCK_WIDTH / 2, right = UI_LOCK_WIDTH - 36;
    char label[128];
    ui_clear_page(fb);
    ui_nav_status(fb);
    book_intro_draw_cover(fb);
    draw_book_intro_details(fb);
    if (s_message[0]) {
        copy_text(label, sizeof(label), s_message);
        fit_text(label, 27, right - 36);
        ui_text_fixed_vc(fb, center, 995, 27, label, EPD_DRAW_ALIGN_CENTER, false);
    }
    const int button_px = book_intro_title_px();
    for (int i = 0; i < 3; ++i)
        book_intro_draw_button(fb, book_intro_button(i), book_intro_button_label(i), button_px,
                               i == 1, i != 2 || s_intro.has_position);

    if (!s_intro.confirm) return;
    const int top = UI_LOCK_HEIGHT - 373;
    ui_nav_draw_action_card(fb, (ui_action_card_t){.top = top});
    epd_fill_rect((EpdRect){0, UI_NAV_TOP, UI_LOCK_WIDTH, UI_LOCK_HEIGHT - UI_NAV_TOP}, UI_GRAY_WHITE, fb);
    ui_text_fixed_vc(fb, center, top + 59, 39, UI_MSG("从头阅读"), EPD_DRAW_ALIGN_CENTER, false);
    ui_snprintf(label, sizeof(label), UI_MSG("从头阅读将覆盖当前 %u%% 的阅读进度。"), (unsigned)s_intro.progress.pct);
    ui_text_fixed_vc(fb, center, top + 130, ui_text_fit_px(30, label, right - 36, 42),
                     label, EPD_DRAW_ALIGN_CENTER, false);
    const char *keep = UI_MSG("书签、摘录和累计阅读时长会保留。");
    ui_text_fixed_vc(fb, center, top + 181, ui_text_fit_px(28, keep, right - 36, 42),
                     keep, EPD_DRAW_ALIGN_CENTER, false);
    EpdRect cancel = book_intro_confirm_button(false), restart = book_intro_confirm_button(true);
    book_intro_draw_button(fb, cancel, UI_MSG("取消"),
                           ui_text_fit_px(32, UI_MSG("取消"), cancel.width - 20, 48), true, true);
    book_intro_draw_button(fb, restart, UI_MSG("确认从头阅读"),
                           ui_text_fit_px(32, UI_MSG("确认从头阅读"), restart.width - 20, 48), false, true);
}

static app_redraw_t book_intro_back(app_ctx_t *ctx) {
    if (s_intro.confirm) {
        s_intro.confirm = false;
        return APP_REDRAW_PAGE;
    }
    const bool from_home = s_intro.from_home;
    book_intro_clear();
    s_view = SHELF;
    s_message[0] = 0;
    if (from_home) {
        ui_nav_request(ctx, 0);
        return APP_REDRAW_NONE;
    }
    return APP_REDRAW_PAGE;
}

static app_redraw_t book_intro_open(app_ctx_t *ctx, bool restart) {
    s_intro.confirm = false;
    if (!book_intro_source_matches()) {
        copy_text(s_message, sizeof(s_message), UI_MSG("文件不可读，请检查 TF 卡和书籍文件"));
        return APP_REDRAW_PAGE;
    }
    s_message[0] = 0;
    free(s_intro.cover);
    s_intro.cover = NULL;
    s_intro.width = s_intro.height = 0;
    s_intro.cover_pending = s_intro.details_pending = true;
    if (open_book_mode(ctx, s_intro.path, restart)) {
        s_reader_return_home = s_intro.from_home;
        book_intro_clear();
    } else if (!s_message[0]) {
        copy_text(s_message, sizeof(s_message), UI_MSG("无法打开图书，请检查文件"));
    }
    return APP_REDRAW_PAGE;
}

static app_redraw_t book_intro_gesture(app_ctx_t *ctx, const ui_gesture_event_t *ev) {
    if (ev->type != UI_GESTURE_TAP) return APP_REDRAW_NONE;
    if (s_intro.confirm) {
        if (ui_rect_hit(book_intro_confirm_button(true), ev->x0, ev->y0)) return book_intro_open(ctx, true);
        if (ui_rect_hit(book_intro_confirm_button(false), ev->x0, ev->y0) ||
            ev->y0 < UI_LOCK_HEIGHT - 373) return book_intro_back(ctx);
        return APP_REDRAW_NONE;
    }
    if (ui_rect_hit(book_intro_button(0), ev->x0, ev->y0)) return book_intro_back(ctx);
    if (ui_rect_hit(book_intro_button(1), ev->x0, ev->y0)) return book_intro_open(ctx, false);
    if (s_intro.has_position && ui_rect_hit(book_intro_button(2), ev->x0, ev->y0)) {
        s_intro.confirm = true;
        return APP_REDRAW_PAGE;
    }
    return APP_REDRAW_NONE;
}
