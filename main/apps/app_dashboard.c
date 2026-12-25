/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 * Modified derivative: compact home layout and draw four calendar weeks of measured reading.
 * 自定义固件修改：首页精简标题，阅读记录改为四周灰阶热力图。
 *
 * 中文：首页分列显示最近阅读的图书、文档与四周阅读记录；封面跨页面缓存。
 * English: Home shows separate recent book/document columns and four weeks of history; covers survive tab changes.
 * 用户修订：库中没有MD时，右列从第二本最近阅读图书开始显示，保留列表样式。
 * User revision: when no Markdown exists, the right list starts with the second recent book, retaining its layout.
 */
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#ifndef PICO_HOST_SIMULATOR
// TF卡FatFS不支持符号链接；模拟器保留lstat检查。/ FatFS has no symlinks; retain lstat checks on the host.
#define lstat stat
#endif

#include "app.h"
#include "shelf_perf.h"
#include "app_content_open.h"
#include "app_font_context.h"
#include "app_registry.h"
#include "book_cover.h"
#include "ui_book_cover.h"
#include "book_index_cache.h"
#include "ui_image_dither.h"
#include "book_epub.h"
#include "book_progress.h"
#include "book_progress_kv.h"
#include "book_progress_snapshot.h"
#include "book_recent_index.h"
#include "book_store.h"
#include "book_title.h"
#include "book_reading_stats.h"
#include "document_store.h"
#include "content_library.h"
#include "ui_lunar.h"
#include "ui_banner.h"
#include "ui_bitmap.h"
#include "display.h"
#include "e0470_epaper_waveform.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "read_pico_sd.h"
#include "settings.h"
#include "ttf_font.h"
#include "ui_gesture.h"
#include "ui_kit.h"
#include "ui_nav.h"
#include "ui_menu.h"
#include "standard_font_install.h"
#include "ui_standard_font.h"

typedef struct {
    char path[BOOK_STORE_PATH_MAX];
    char title[128];
    char author[128];
    uint8_t *cover;
    unsigned cover_width,cover_height;
    time_t modified;
    book_progress_t progress;
    bool has_progress, metadata_ready;
} home_book_t;

static home_book_t s_current, s_recent[6];
#define HOME_DOCUMENT_COUNT BOOK_RECENT_DOCUMENTS
#define HOME_RECENT_HEIGHT 440
#define HOME_RECORD_TOP (UI_STATUS_HEIGHT+UI_HOME_MODULE_HEIGHT)
#define HOME_RECENT_TOP (HOME_RECORD_TOP+UI_HOME_MODULE_HEIGHT)
_Static_assert(HOME_RECENT_TOP+HOME_RECENT_HEIGHT==UI_NAV_TOP,"Home sections must fill the screen");
static document_entry_t s_recent_documents[HOME_DOCUMENT_COUNT];
static size_t s_recent_document_count;
static bool s_has_documents;
static struct {
    uint32_t media;
    unsigned documents, progress, titles, books;
    bool valid;
} s_document_snapshot;
static unsigned s_home_progress_revision, s_home_title_revision;
#define HOME_DOCUMENT_X 272
#define HOME_DOCUMENT_WIDTH (648 - HOME_DOCUMENT_X)
typedef struct {
    int week_y, grid_y, col_x, col_step, row_step, month_x;
    int recent_rule, list_y, content_end, rows, row_height;
} home_geometry_t;
enum {
    HOME_HEAT_COLS = 7,
    HOME_HEAT_ROWS = 4,
    HOME_HEAT_CELL = 44,
    HOME_HEAT_LABEL_PX = 34,
    HOME_HEAT_WEEK_GAP = 6,
    HOME_HEAT_TODAY_GAP = 4,
    HOME_HEAT_TODAY_HEIGHT = 3,
};
static EpdRect home_heatmap_cell(home_geometry_t g, int col, int row) {
    return (EpdRect){g.col_x - HOME_HEAT_CELL / 2 + col * g.col_step,
                     g.grid_y + row * g.row_step, HOME_HEAT_CELL, HOME_HEAT_CELL};
}

static home_geometry_t home_geometry(void) {
    home_geometry_t g={0};
    // 星期、方格和当天标记整体居中。/ Center the weekdays, grid and today marker as one group.
    g.col_step=62;
    g.row_step=g.col_step;
    g.col_x=(UI_LOCK_WIDTH-(HOME_HEAT_COLS-1)*g.col_step)/2;
    g.month_x=g.col_x-42;
    const int grid_height=HOME_HEAT_CELL+(HOME_HEAT_ROWS-1)*g.row_step;
    const int week_height=HOME_HEAT_LABEL_PX+HOME_HEAT_WEEK_GAP;
    const int block_height=week_height+grid_height+HOME_HEAT_TODAY_GAP+HOME_HEAT_TODAY_HEIGHT;
    const int block_top=HOME_RECORD_TOP+(UI_HOME_MODULE_HEIGHT-block_height)/2;
    g.week_y=block_top+HOME_HEAT_LABEL_PX/2;
    g.grid_y=block_top+week_height;
    g.recent_rule=HOME_RECENT_TOP;
    g.list_y=HOME_RECENT_TOP+16;
    g.content_end=UI_NAV_TOP-16;
    int minimum_row=ui_text_line_height(UI_TEXT_BODY)+38;
    g.rows=(g.content_end-g.list_y)/minimum_row;
    if(g.rows>HOME_DOCUMENT_COUNT)g.rows=HOME_DOCUMENT_COUNT;
    if(g.rows<1)g.rows=1;
    g.row_height=(g.content_end-g.list_y)/g.rows;
    return g;
}
typedef struct {
    char path[BOOK_STORE_PATH_MAX];
    char title[128];
    char author[128];
    off_t size;
    time_t modified;
    uint32_t file_epoch;
    uint8_t *pixels;
    unsigned width,height;
} home_cover_cache_t;
static home_cover_cache_t s_cover_cache[7];
static int s_cover_next;
static unsigned s_recent_title_row;
static EpdRect s_cover_refresh;
static bool s_scan_pending;
typedef enum { HOME_READY, HOME_RECENTS, HOME_BANNER, HOME_BOOKS } home_load_t;
static home_load_t s_home_load;
static bool s_home_prepared_once;
static bool s_home_wake_banner;
static unsigned s_home_banner_next;
static int64_t s_home_next_ms;
static bool s_books_cache_valid;
static bool s_cached_sd_present;
static bool s_cached_sd_mounted;
static unsigned s_cached_store_revision;
static char s_cached_books_dir[128];
static char s_cached_last_path[BOOK_STORE_PATH_MAX];
static EpdRect s_area;
static uint32_t s_reading_days[30];
static bool s_reading_days_valid;
static uint32_t s_reading_end_day;
static int64_t s_home_date_due_ms;
static bool s_home_force_full_once;

static home_book_t *book_at(int index);

static bool is_book(const char *name) {
    if (!name[0] || name[0] == '.' || !strncmp(name, "._", 2)) return false;
    const char *dot = strrchr(name, '.');
    return dot && (!strcasecmp(dot, ".epub") || !strcasecmp(dot, ".txt"));
}
static void copy_title(char *dst, size_t cap, const char *src) {
    size_t n = strlen(src);
    if (n >= cap) {
        n = cap - 1;
        while (n && ((unsigned char)src[n] & 0xc0) == 0x80) --n;
    }
    memcpy(dst, src, n);
    dst[n] = 0;
}

static void title_for(home_book_t *item) {
    if (!book_title_display(item->path, item->title, sizeof(item->title)))
        copy_title(item->title, sizeof(item->title), UI_MSG("未命名"));
}

static bool update_epub_title(home_book_t *item, bool allow_parse) {
    if (item->metadata_ready) return false;
    const char *ext = strrchr(item->path, '.');
    if (!ext || strcasecmp(ext, ".epub")) return false;
    char embedded[sizeof(item->title)], author[sizeof(item->author)];
    esp_err_t result = allow_parse
        ? book_epub_metadata(item->path, embedded, sizeof(embedded), author, sizeof(author))
        : book_epub_metadata_cached(item->path, embedded, sizeof(embedded), author, sizeof(author));
    item->metadata_ready = allow_parse || result == ESP_OK;
    if (result != ESP_OK) return false;
    char title[sizeof(item->title)];
    if (!book_title_resolve(item->path, embedded, title, sizeof(title))) return false;
    bool changed = strcmp(item->title, title) || strcmp(item->author, author);
    copy_title(item->title, sizeof(item->title), title);
    copy_title(item->author, sizeof(item->author), author);
    return changed;
}

static void consider_book(const char *path, const struct stat *st) {
    if (s_current.path[0] && !strcmp(path, s_current.path)) return;
    book_progress_t progress = {0};
    bool has_progress = st->st_size >= 0 && (uint64_t)st->st_size <= UINT32_MAX &&
                        book_progress_load(path, (uint32_t)st->st_size, &progress);
    if (!has_progress) return;
    uint64_t score = has_progress ? (UINT64_C(1) << 32) + progress.last_open_s : (uint64_t)st->st_mtime;
    int slot = -1;
    for (int i = 0; i < 6; ++i) {
        uint64_t other = s_recent[i].has_progress ?
            (UINT64_C(1) << 32) + s_recent[i].progress.last_open_s : (uint64_t)s_recent[i].modified;
        if (!s_recent[i].path[0] || score > other) { slot = i; break; }
    }
    if (slot < 0) return;
    for (int i = 5; i > slot; --i) s_recent[i] = s_recent[i - 1];
    memset(&s_recent[slot], 0, sizeof(s_recent[slot]));
    ui_snprintf(s_recent[slot].path, sizeof(s_recent[slot].path), "%s", path);
    s_recent[slot].modified = st->st_mtime;
    s_recent[slot].has_progress = has_progress;
    if (has_progress) s_recent[slot].progress = progress;
}

static void scan_root(const char *root) {
    DIR *dir = opendir(root);
    if (!dir) return;
    struct dirent *entry;
    while ((entry = readdir(dir))) {
        if (!is_book(entry->d_name)) continue;
        char path[BOOK_STORE_PATH_MAX];
        if (ui_snprintf(path, sizeof(path), "%s/%s", root, entry->d_name) >= sizeof(path)) continue;
        struct stat st;
        if (!stat(path, &st) && S_ISREG(st.st_mode)) consider_book(path, &st);
    }
    closedir(dir);
}

static bool load_recent_books(void) {
    const book_recent_view_t *view = book_recent_index_get(true);
    if (!view) return false;
    for (uint32_t i = 0; i < view->book_count && i <= sizeof(s_recent) / sizeof(s_recent[0]); ++i) {
        const book_recent_entry_t *entry = &view->books[i];
        home_book_t *book = i ? &s_recent[i - 1] : &s_current;
        copy_title(book->path, sizeof(book->path), entry->path);
        copy_title(book->title, sizeof(book->title), entry->title);
        book->has_progress = true;
        book->progress = entry->progress;
    }
    return true;
}

static void scan_books(void) {
#ifdef IFINK_WAKE_TONE_TEST
    SHELF_PERF_SCOPE(home_scan, SP_WAKE_HOME_SCAN, 0, 0);
#endif
    s_recent_title_row = 0;
    if (!load_recent_books()) {
        char last[BOOK_STORE_PATH_MAX];
        if (book_progress_last_path(last, sizeof(last)) && is_book(strrchr(last, '/') ? strrchr(last, '/') + 1 : last)) {
            struct stat st;
            if (!stat(last, &st) && S_ISREG(st.st_mode) && st.st_size >= 0 && (uint64_t)st.st_size <= UINT32_MAX &&
                book_progress_load(last, (uint32_t)st.st_size, &s_current.progress)) {
                ui_snprintf(s_current.path, sizeof(s_current.path), "%s", last);
                s_current.has_progress = true;
                title_for(&s_current);
            }
        }
        read_pico_sd_info_t sd = {0};
        read_pico_sd_get_info(&sd);
        if (sd.mounted) {
            if (!strcmp(app_settings_books_dir(), "/sdcard/books")) scan_root("/sdcard/book");
            scan_root(app_settings_books_dir());
        }
        if (book_store_flash_ready()) scan_root("/flash/books");
        for (int i = 0; i < 6; ++i) if (s_recent[i].path[0]) title_for(&s_recent[i]);
    }
    (void)update_epub_title(s_current.path[0] ? &s_current : &s_recent[0], false);
    if (!s_has_documents)
        for (unsigned i = 0; i < sizeof(s_recent)/sizeof(s_recent[0]); ++i)
            if (s_recent[i].path[0]) (void)update_epub_title(&s_recent[i], false);
}

static bool recent_document_current(const char *path, const book_progress_t *progress) {
    struct stat st;
    return !lstat(path, &st) && S_ISREG(st.st_mode) && st.st_size >= 0 &&
        (uint64_t)st.st_size == progress->file_size;
}

// 按持久阅读序号挑选首页条目。/ Select Home entries by persistent reading order.
static void insert_recent_document(const char *path, const book_progress_t *progress) {
    const char *name = strrchr(path,'/') + 1;
    size_t slot = 0;
    while (slot < s_recent_document_count &&
           (s_recent_documents[slot].recent > progress->last_open_s ||
            (s_recent_documents[slot].recent == progress->last_open_s &&
             strcmp(s_recent_documents[slot].path, path) < 0))) ++slot;
    if (slot >= HOME_DOCUMENT_COUNT) return;
    if (s_recent_document_count < HOME_DOCUMENT_COUNT) ++s_recent_document_count;
    for (size_t i = s_recent_document_count - 1; i > slot; --i)
        s_recent_documents[i] = s_recent_documents[i - 1];
    document_entry_t *entry = &s_recent_documents[slot];
    memset(entry, 0, sizeof(*entry));
    if (!book_title_display(path, entry->name, sizeof(entry->name)))
        copy_title(entry->name, sizeof(entry->name), name);
    copy_title(entry->path, sizeof(entry->path), path);
    entry->size = progress->file_size;
    entry->recent = progress->last_open_s;
    entry->pct = progress->pct;
    entry->has_progress = true;
}

static bool consider_document(const char *path, const book_progress_t *progress, void *unused) {
    (void)unused;
    if (document_store_local_path(path) && recent_document_current(path, progress))
        insert_recent_document(path, progress);
    return true;
}

static bool apply_recent_progress_change(unsigned before, unsigned after) {
    book_progress_t progress;
    const char *path = book_progress_snapshot_change(before, after, &progress);
    if (!path) return false;
    if (!document_store_local_path(path)) return true;
    if (!recent_document_current(path, &progress)) return false;
    for (size_t i = 0; i < s_recent_document_count; ++i) {
        if (strcmp(s_recent_documents[i].path, path)) continue;
        // 序号退回时需要从完整列表重新选出被挤掉的候选。
        // Rebuild from the complete list if this entry moves backward in reading order.
        if (progress.last_open_s < s_recent_documents[i].recent) return false;
        --s_recent_document_count;
        memmove(&s_recent_documents[i], &s_recent_documents[i + 1],
                (s_recent_document_count - i) * sizeof(s_recent_documents[0]));
        break;
    }
    insert_recent_document(path, &progress);
    return true;
}

// s_recent排除了s_current；没有s_current时，s_recent[0]已被左列使用。
// s_recent excludes s_current; when current is absent, recent[0] is already featured on the left.
static home_book_t *recent_book_row(size_t row) {
    size_t index=row+(s_current.path[0]?0:1);
    return index<6&&s_recent[index].path[0]?&s_recent[index]:NULL;
}
static const char *recent_list_path(size_t row) {
    if(s_home_load != HOME_READY) return NULL;
    if(s_has_documents)return row<s_recent_document_count?s_recent_documents[row].path:NULL;
    home_book_t *book=recent_book_row(row);return book?book->path:NULL;
}

static bool load_recent_document_summary(void) {
    const book_recent_view_t *view = book_recent_index_get(true);
    if (!view) return false;
    s_recent_document_count = view->document_count;
    for (size_t i = 0; i < s_recent_document_count; ++i) {
        const book_recent_entry_t *source = &view->documents[i];
        document_entry_t *entry = &s_recent_documents[i];
        copy_title(entry->path, sizeof(entry->path), source->path);
        copy_title(entry->name, sizeof(entry->name), source->title);
        entry->size = source->progress.file_size;
        entry->recent = source->progress.last_open_s;
        entry->pct = source->progress.pct;
        entry->has_progress = true;
    }
    return true;
}

static void refresh_recent_documents(void) {
    SHELF_PERF_SCOPE(home_recents, SP_HOME_RECENTS_CACHE, 0, 0);
    const uint32_t media = book_index_cache_epoch();
    const unsigned docs = document_store_revision();
    const unsigned progress = progress_kv_revision();
    const unsigned titles = book_title_revision();
    const unsigned books = book_store_revision();
    if (s_document_snapshot.valid && s_document_snapshot.media == media &&
        s_document_snapshot.documents == docs && s_document_snapshot.titles == titles &&
        s_document_snapshot.books == books) {
        if (s_document_snapshot.progress == progress) {
            home_recents.b = 1;
            return;
        }
        if (apply_recent_progress_change(s_document_snapshot.progress, progress)) {
            s_document_snapshot.progress = progress;
            home_recents.b = 2;
            return;
        }
    }
    s_document_snapshot.valid = false;
    // 文档存在就保留文档列，包括尚未阅读的文档。/ Keep the document column even if every document is unread.
    s_has_documents=document_store_has_local();
    s_recent_document_count = 0;
    memset(s_recent_documents, 0, sizeof(s_recent_documents));
    // An unavailable directory can look empty. Do not retain the book-column fallback
    // across entry; also skip the progress walk when no local document was found.
    if (!s_has_documents) return;
    if (load_recent_document_summary()) home_recents.b = 3;
    else if (book_progress_snapshot_list(consider_document, NULL) != ESP_OK) {
        s_recent_document_count = 0;
        memset(s_recent_documents, 0, sizeof(s_recent_documents));
        return;
    }
    s_document_snapshot.media = media;
    s_document_snapshot.documents = docs;
    s_document_snapshot.progress = progress;
    s_document_snapshot.titles = titles;
    s_document_snapshot.books = books;
    s_document_snapshot.valid = true;
}

static void refresh_progress(void) {
    for (int i = 0; i < 7; ++i) {
        home_book_t *item = book_at(i);
        struct stat st;
        if (!item->path[0] || stat(item->path, &st) || !S_ISREG(st.st_mode) ||
            st.st_size < 0 || (uint64_t)st.st_size > UINT32_MAX) continue;
        item->has_progress = book_progress_load(item->path, (uint32_t)st.st_size, &item->progress);
    }
}

static void remember_scan_state(const read_pico_sd_info_t *sd) {
    s_books_cache_valid = true;
    s_cached_store_revision = book_store_revision();
    s_home_progress_revision = progress_kv_revision();
    s_home_title_revision = book_title_revision();
    s_cached_sd_present = sd->present;
    s_cached_sd_mounted = sd->mounted;
    ui_snprintf(s_cached_books_dir, sizeof(s_cached_books_dir), "%s", app_settings_books_dir());
    s_cached_last_path[0] = 0;
    (void)book_progress_last_path(s_cached_last_path, sizeof(s_cached_last_path));
}

static home_book_t *book_at(int index) { return index ? &s_recent[index - 1] : &s_current; }
static void clear_cover_cache(void) {
    for (int i = 0; i < 7; ++i) {
        free(s_cover_cache[i].pixels);
        memset(&s_cover_cache[i], 0, sizeof(s_cover_cache[i]));
    }
    s_current.cover = NULL;
    for (int i = 0; i < 6; ++i) s_recent[i].cover = NULL;
}

static void restore_cover_cache(void) {
#ifdef IFINK_WAKE_TONE_TEST
    SHELF_PERF_SCOPE(home_cover_cache, SP_WAKE_HOME_COVER_CACHE, 0, 0);
#endif
    home_cover_cache_t old[7];
    memcpy(old, s_cover_cache, sizeof(old));
    memset(s_cover_cache, 0, sizeof(s_cover_cache));
    for (int i = 0; i < 7; ++i) {
        home_book_t *book = book_at(i);
        struct stat st;
        book->cover = NULL;
        if (!book->path[0] || stat(book->path, &st) || !S_ISREG(st.st_mode)) continue;
        for (int j = 0; j < 7; ++j) {
            if (!old[j].pixels || strcmp(book->path, old[j].path) ||
                strcmp(book->title, old[j].title) || strcmp(book->author, old[j].author) ||
                st.st_size != old[j].size || st.st_mtime != old[j].modified ||
                old[j].file_epoch != book_index_cache_file_epoch(st.st_size, st.st_mtime)) continue;
            s_cover_cache[i] = old[j];
            book->cover = old[j].pixels;
            book->cover_width=old[j].width;book->cover_height=old[j].height;
            old[j].pixels = NULL;
            break;
        }
    }
    for (int i = 0; i < 7; ++i) free(old[i].pixels);
}

static bool load_cover(home_book_t *item, int slot, bool allow_decode) {
    book_cover_size_t size = BOOK_COVER_LARGE;
    const uint32_t caps = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
    uint8_t *pixels = heap_caps_malloc(book_cover_capacity(size), caps);
    if (!pixels) {
        size = BOOK_COVER_SMALL;
        pixels = heap_caps_malloc(book_cover_capacity(size), caps);
    }
    unsigned width=0,height=0;
    bool ok = pixels && book_cover_load_fitted_gray(item->path, item->title, item->author,
                                              size, pixels, allow_decode, NULL,&width,&height);
    if (!ok) { free(pixels); return false; }
    struct stat st;
    if (stat(item->path, &st) || !S_ISREG(st.st_mode)) { free(pixels); return false; }
    home_cover_cache_t *cached = &s_cover_cache[slot];
    free(cached->pixels);
    ui_snprintf(cached->path, sizeof(cached->path), "%s", item->path);
    ui_snprintf(cached->title, sizeof(cached->title), "%s", item->title);
    ui_snprintf(cached->author, sizeof(cached->author), "%s", item->author);
    cached->size = st.st_size;
    cached->modified = st.st_mtime;
    cached->file_epoch = book_index_cache_file_epoch(st.st_size, st.st_mtime);
    cached->pixels = pixels;
    cached->width=width;cached->height=height;
    item->cover = pixels;
    item->cover_width=width;item->cover_height=height;
    return ok;
}

static bool prepare_featured_cover(bool allow_decode) {
    if (s_cover_next) return false;
    int slot = s_current.path[0] ? 0 : 1;
    home_book_t *item = book_at(slot);
    bool loaded = item->path[0] && !item->cover && load_cover(item, slot, allow_decode);
    s_cover_next = allow_decode || loaded || item->cover || !item->path[0];
    return loaded;
}

static void fit(char *title, int px, int width) {
    while (*title && ui_text_fixed_width_px(ui_text_effective_px(px), title) > width) {
        size_t n = strlen(title) - 1;
        while (n && ((unsigned char)title[n] & 0xc0) == 0x80) --n;
        title[n] = 0;
    }
}

// 两列标题单行截断，不加提示；注释可以两行，保留UTF8边界。
// Keep titles on one silently truncated line; captions may wrap to two lines at UTF-8 boundaries.
typedef struct {
    char lines[2][256];
    int px, count, line_height;
} recent_title_layout_t;

static recent_title_layout_t recent_title_layout_role(const char *title, int width, int role, int max_lines) {
    recent_title_layout_t layout = {.px = ui_text_effective_px(role),.line_height=ui_text_line_height(role)};
    int px = layout.px;
    char (*lines)[256] = layout.lines;
    const char *next = title;
    for (int row = 0; row < max_lines; ++row) {
        size_t used = 0;
        while (*next && used + 5 < sizeof(lines[row])) {
            unsigned char ch = (unsigned char)*next;
            size_t bytes = ch < 0x80 ? 1 : ch < 0xe0 ? 2 : ch < 0xf0 ? 3 : 4;
            if (strlen(next) < bytes) break;
            memcpy(lines[row] + used, next, bytes);
            lines[row][used + bytes] = 0;
            if (ui_text_fixed_width_px(px, lines[row]) > width) { lines[row][used] = 0; break; }
            used += bytes;
            next += bytes;
        }
    }
    layout.count = lines[1][0] ? 2 : lines[0][0] ? 1 : 0;
    return layout;
}

static recent_title_layout_t recent_title_layout(const char *title,int width) { return recent_title_layout_role(title,width,UI_TEXT_BODY,1); }
static int draw_recent_title_layout(uint8_t *fb, const recent_title_layout_t *layout, int x, int y, bool centered) {
    for (int row = 0; row < layout->count; ++row)
        ui_text_fixed_vc(fb, x, y+row*layout->line_height, layout->px, layout->lines[row],
                         centered ? EPD_DRAW_ALIGN_CENTER : EPD_DRAW_ALIGN_LEFT, false);
    return y+(layout->count>0?layout->count-1:0)*layout->line_height+layout->line_height/2;
}

static int draw_recent_title(uint8_t *fb, const char *title, int x, int y, int width, bool centered) {
    recent_title_layout_t layout = recent_title_layout(title, width);
    return draw_recent_title_layout(fb, &layout, x, y, centered);
}

// 图书和文档共用四像素极简进度条，读取真实进度并限制填充范围。
// Books and documents share a four-pixel progress bar with bounded real-progress fill.
static void draw_recent_progress(uint8_t *fb, int x, int y, int width, unsigned pct) {
    EpdRect track = {x, y, width, 4};
    epd_fill_rect(track, 0xc0, fb);
    if (pct > 100) pct = 100;
    track.width = (width * pct + 99) / 100;
    if (track.width > 0) epd_fill_rect(track, UI_GRAY_BLACK, fb);
}

typedef struct {
    EpdRect cover;
    recent_title_layout_t title;
    char percent[8];
    unsigned progress;
    int title_top, percent_top, percent_px;
} home_featured_layout_t;

static home_featured_layout_t home_featured_layout(const home_book_t *book) {
    home_featured_layout_t layout = {
        .title=recent_title_layout(book->title,172),
        .progress=book->has_progress?(book->progress.pct>100?100:book->progress.pct):0,
        .percent_px=ui_text_effective_px(UI_TEXT_CAPTION),
    };
    ui_snprintf(layout.percent,sizeof(layout.percent),"%u%%",layout.progress);

    unsigned width,height;
    book_cover_fit_size(book->cover_width?book->cover_width:BOOK_COVER_W,
                        book->cover_height?book->cover_height:BOOK_COVER_H,188,246,&width,&height);
    int title_above=0,title_below=0,percent_above=0,percent_below=0;
    if (layout.title.count)
        ui_text_fixed_measure_px(layout.title.px,layout.title.lines[0],&title_above,&title_below);
    ui_text_fixed_measure_px(layout.percent_px,layout.percent,&percent_above,&percent_below);

    const int title_offset=(int)height+20;
    const int percent_offset=title_offset+title_above+title_below+4;
    const int group_height=percent_offset+percent_above+percent_below;
    const int top=HOME_RECENT_TOP+(HOME_RECENT_HEIGHT-group_height)/2;
    layout.cover=(EpdRect){122-(int)width/2,top,(int)width,(int)height};
    layout.title_top=top+title_offset;
    layout.percent_top=top+percent_offset;
    return layout;
}

static void draw_cover(uint8_t *fb, const home_book_t *item, EpdRect box) {
    if (item->cover) {
#ifdef IFINK_COVER_MIDTONE_DITHER
        const bool wide_dither = book_cover_has_flat_midtones(item->cover,item->cover_width,item->cover_height);
#endif
        // 与书架共用完整封面缓存；保持比例，不裁剪原图。/ Share the shelf's full-cover cache and preserve aspect ratio without cropping.
        for (int y = 0; y < box.height; ++y)
            for (int x = 0; x < box.width; ++x) {
                unsigned sx=(unsigned)((uint64_t)(unsigned)x*item->cover_width/(unsigned)box.width);
                unsigned sy=(unsigned)((uint64_t)(unsigned)y*item->cover_height/(unsigned)box.height);
                const uint8_t gray = item->cover[sy * item->cover_width + sx];
#ifdef IFINK_COVER_MIDTONE_DITHER
                if (wide_dither) {
                    epd_draw_pixel(box.x+x,box.y+y,ui_image_dither_cover_gray(gray,box.x+x,box.y+y),fb);
                    continue;
                }
#endif
                epd_draw_pixel(box.x + x, box.y + y,
                               ui_image_dither_gray(gray, box.x + x, box.y + y), fb);
            }
    } else {
        epd_fill_rect(box, UI_GRAY_LIGHT, fb);
        char title[128]; ui_snprintf(title, sizeof(title), "%s", item->title);
        fit(title, 24, box.width - 16);
        ui_text_vc(fb, box.x + box.width / 2, box.y + box.height / 2, 24, title, EPD_DRAW_ALIGN_CENTER, false);
    }
    ui_book_cover_frame(fb, box);
}

// 周一为第一列，末行是当前周；未来日期不索引历史数组。
// Monday starts each row; the last row is the current week. Future cells have no history index.
static int home_heatmap_history_index(uint32_t end_day, int row, int column) {
    if (!end_day || row < 0 || row >= 4 || column < 0 || column >= 7) return -1;
    int today_column = (end_day + 3) % 7; // Unix day zero was Thursday.
    int ago = 21 + today_column - (row * 7 + column);
    return ago < 0 ? -1 : 29 - ago;
}

// 使用每日目标统一热力图与列表刻度：只要读过就有填色，达标后饱和至最深灰。
// Share the daily target with list bars: any measured time gets a fill and reaching the target saturates at the darkest gray.
static uint8_t home_heatmap_gray(uint32_t seconds, unsigned target_minutes) {
    if(target_minutes<30||target_minutes>180||target_minutes%30)target_minutes=90;
    unsigned target=target_minutes*60;
    if (!seconds) return 0xff;
    if (seconds >= target) return 0x33;
    unsigned steps = 1 + (seconds - 1) * 11 / (target-1);
    return (uint8_t)((15 - steps) * 17);
}

// 对勾在整格居中，沿中心线盖半径2的圆形成五像素圆头笔画，保留约70%黑。
// Center the check and stamp radius-two disks along its centerline for five-pixel round caps, retaining roughly70% black.
static void home_heatmap_check(uint8_t *fb, EpdRect cell) {
    const int points[3][2]={{10,23},{18,30},{33,14}};
    for(int segment=0;segment<2;++segment){
        int x=points[segment][0],y=points[segment][1];
        int end_x=points[segment+1][0],end_y=points[segment+1][1];
        int dx=abs(end_x-x),dy=-abs(end_y-y),sx=x<end_x?1:-1,sy=y<end_y?1:-1,error=dx+dy;
        while(true){
            epd_fill_circle(cell.x+x,cell.y+y,2,0x55,fb);
            if(x==end_x&&y==end_y)break;
            int twice=2*error;
            if(twice>=dy){error+=dy;x+=sx;}
            if(twice<=dx){error+=dx;y+=sy;}
        }
    }
}

static const char *const home_months[] = {"JAN", "FEB", "MAR", "APR", "MAY", "JUN", "JUL", "AUG", "SEP", "OCT", "NOV", "DEC"};

// 月初按格子的实际日历日期识别，包括本周尚未来到的日期。/ Detect first-of-month cells by calendar date, including upcoming weekdays.
static int home_heatmap_cell_month(uint32_t end_day, int row, int col) {
    if (!end_day || row < 0 || row >= 4 || col < 0 || col >= 7) return -1;
    int64_t day = (int64_t)end_day - 21 - (end_day + 3) % 7 + row * 7 + col;
    if (day < 0) return -1;
    time_t seconds = (time_t)(day * 86400); struct tm date;
    return gmtime_r(&seconds, &date) && date.tm_mday == 1 ? date.tm_mon : -1;
}
static int home_heatmap_row_month(uint32_t end_day, int row) {
    for (int col = 0; col < 7; ++col) {
        int month=home_heatmap_cell_month(end_day,row,col);
        if(month>=0)return month;
    }
    return -1;
}

// 每个位置保留自己的横幅位图和配置。/ Each home slot owns its banner bitmap and settings.
typedef struct {
    content_banner_config_t config;
    uint32_t media_epoch;
    int weight, language;
    bool builtin_font;
    char font[TTF_FONT_PATH_MAX];
    struct { off_t size; time_t modified; } files[3];
} home_banner_key_t;
static struct {
    uint8_t *bitmap;
    bool valid;
    home_banner_key_t key;
} s_home_banners[HOME_WIDGET_SLOT_COUNT];
static home_widget_t s_home_widgets[HOME_WIDGET_SLOT_COUNT]={HOME_WIDGET_BANNER,HOME_WIDGET_READING};
static content_banner_config_t s_home_banner_config[HOME_WIDGET_SLOT_COUNT];
static uint8_t s_home_targets[HOME_WIDGET_SLOT_COUNT]={90,90};
static bool s_home_calendar_sunday[HOME_WIDGET_SLOT_COUNT];
static bool s_home_calendar_show_lunar[HOME_WIDGET_SLOT_COUNT];

static int home_widget_top(unsigned slot) {
    return UI_STATUS_HEIGHT+(int)slot*UI_HOME_MODULE_HEIGHT;
}
static home_geometry_t home_record_geometry(unsigned slot) {
    home_geometry_t g=home_geometry();
    const int shift=home_widget_top(slot)-HOME_RECORD_TOP;
    g.week_y+=shift;
    g.grid_y+=shift;
    return g;
}
static void clear_home_banner(unsigned slot) {
    free(s_home_banners[slot].bitmap);
    s_home_banners[slot].bitmap=NULL;
    s_home_banners[slot].valid=false;
}
static void clear_quote_bitmap(void) {
    for(unsigned slot=0;slot<HOME_WIDGET_SLOT_COUNT;++slot)clear_home_banner(slot);
}
static void load_home_widgets(void) {
    for(unsigned slot=0;slot<HOME_WIDGET_SLOT_COUNT;++slot){
        s_home_widgets[slot]=content_home_widget(slot);
        switch(s_home_widgets[slot]){
        case HOME_WIDGET_BANNER: content_widget_banner_load(slot,&s_home_banner_config[slot]);break;
        case HOME_WIDGET_READING: s_home_targets[slot]=content_home_widget_target(slot);break;
        case HOME_WIDGET_CALENDAR:
            s_home_calendar_sunday[slot]=content_home_calendar_sunday(slot);
            s_home_calendar_show_lunar[slot]=content_home_calendar_show_lunar(slot);
            break;
        default: break;
        }
        if(s_home_widgets[slot]!=HOME_WIDGET_BANNER)clear_home_banner(slot);
    }
}
static bool quote_bitmap_key(const content_banner_config_t *cfg,home_banner_key_t *key){
    memset(key,0,sizeof(*key));key->config=*cfg;
    key->media_epoch=book_index_cache_epoch();key->weight=ttf_get_weight();
    key->language=app_settings_language();key->builtin_font=ttf_font_is_builtin();
    ui_snprintf(key->font,sizeof(key->font),"%s",ttf_font_path());
    const char *paths[]={cfg->mode?cfg->image:"",cfg->show_text?cfg->font:"",key->builtin_font?"":key->font};
    for(unsigned i=0;i<3;++i){
        if(!paths[i][0])continue;
        struct stat st;
        if(stat(paths[i],&st)||!S_ISREG(st.st_mode)){
            if(i==0&&!strcmp(paths[i],CONTENT_BANNER_DEFAULT_IMAGE))continue;
            return false;
        }
        key->files[i].size=st.st_size;key->files[i].modified=st.st_mtime;
    }
    return true;
}
static void prepare_banner(unsigned slot) {
    SHELF_PERF_SCOPE(banner_perf,SP_HOME_BANNER,(int)slot,0);
    const content_banner_config_t *cfg=&s_home_banner_config[slot];
    home_banner_key_t key;
    bool reusable=quote_bitmap_key(cfg,&key);
    if(reusable&&s_home_banners[slot].valid&&s_home_banners[slot].bitmap&&
       !memcmp(&key,&s_home_banners[slot].key,sizeof(key))){banner_perf.b=1;return;}
    clear_home_banner(slot);
    bool fits;
#ifdef IFINK_BANNER_LAYER_TEST
    int layer_hits=0;
    if(reusable&&!(s_home_widgets[0]==HOME_WIDGET_BANNER&&s_home_widgets[1]==HOME_WIDGET_BANNER)&&
       ui_banner_home_layers(cfg,0,false,&s_home_banners[slot].bitmap,&layer_hits)){
        s_home_banners[slot].key=key;s_home_banners[slot].valid=true;
        banner_perf.b=4+layer_hits;
        return;
    }
#endif
    if(ui_banner_preview_config(cfg,0,false,&s_home_banners[slot].bitmap,&fits)) {
        if(reusable){s_home_banners[slot].key=key;s_home_banners[slot].valid=true;}
    } else {
        // 图片缺失时仍显示格言，并在卡重新挂载时重试。/ Keep the quote on missing artwork and retry on media recovery.
        banner_perf.b=2;
        content_banner_config_t fallback=*cfg;
        fallback.mode=0;
        (void)ui_banner_preview_config(&fallback,0,false,&s_home_banners[slot].bitmap,&fits);
    }
}
static void prepare_quote_bitmap(void){
    for(unsigned slot=0;slot<HOME_WIDGET_SLOT_COUNT;++slot)
        if(s_home_widgets[slot]==HOME_WIDGET_BANNER)prepare_banner(slot);
}
static void draw_home_banner(uint8_t *fb,unsigned slot) {
    SHELF_PERF_SCOPE(banner_paint,SP_HOME_BANNER_PAINT,(int)slot,0);
    const int top=home_widget_top(slot);
    if(s_home_banners[slot].bitmap && (s_home_load==HOME_READY || s_home_wake_banner)){
        ui_bitmap_draw(fb,(EpdRect){0,top,UI_LOCK_WIDTH,UI_HOME_MODULE_HEIGHT},s_home_banners[slot].bitmap);
        return;
    }
    ui_banner_widget_text(fb,&s_home_banner_config[slot],top);
}

#include "home_calendar_ui.h"
#include "dashboard_history_ui.h"

static void home_exit(app_ctx_t *ctx) {
#ifdef IFINK_NAV_HEATMAP_WHITE
    if (!s_history_open && s_calendar_editor<0 && s_reading_days_valid &&
        !ui_standard_font_visible(STANDARD_FONT_HOME) && !ui_standard_font_visible(STANDARD_DICTIONARY_HOME)) {
        for(unsigned slot=0;slot<HOME_WIDGET_SLOT_COUNT;++slot)if(s_home_widgets[slot]==HOME_WIDGET_READING) {
            const home_geometry_t g=home_record_geometry(slot);
            display_capture_home_heatmap(ctx->hl,home_heatmap_cell(g,0,0),g.col_step,g.row_step,HOME_HEAT_COLS,HOME_HEAT_ROWS);
            break;
        }
    }
#endif
    ui_standard_font_leave(STANDARD_FONT_HOME);
    ui_standard_font_leave(STANDARD_DICTIONARY_HOME);
    (void)ctx;
    if (!s_home_prepared_once) s_home_load = HOME_RECENTS;
}

static void draw_featured_book(uint8_t *fb, home_geometry_t g) {
    s_cover_refresh = (EpdRect){0};
    SHELF_PERF_SCOPE(featured_paint,SP_HOME_FEATURED_PAINT,0,0);
    home_book_t *featured=s_current.path[0]?&s_current:&s_recent[0];
    if(featured->path[0]) {
        home_featured_layout_t layout=home_featured_layout(featured);
        draw_cover(fb,featured,layout.cover);
#ifndef IFINK_COVER_MIDTONE_DITHER
        if (book_cover_has_flat_midtones(featured->cover, featured->cover_width, featured->cover_height))
            s_cover_refresh = layout.cover;
#endif
        draw_recent_progress(fb,36,layout.cover.y+layout.cover.height+8,172,layout.progress);
        if (layout.title.count)
            ui_text_fixed_ink_top(fb,122,layout.title_top,layout.title.px,layout.title.lines[0],EPD_DRAW_ALIGN_CENTER);
        ui_text_fixed_ink_top(fb,122,layout.percent_top,layout.percent_px,layout.percent,EPD_DRAW_ALIGN_CENTER);
    } else draw_recent_title(fb,UI_MSG("暂无阅读图书"),122,g.list_y+(g.content_end-g.list_y)/2,172,true);
}

static void draw_recent_row(uint8_t *fb, home_geometry_t g, size_t row) {
    home_book_t *book = s_has_documents ? NULL : recent_book_row(row);
    unsigned pct = s_has_documents ? s_recent_documents[row].pct : book->progress.pct;
    const char *name = s_has_documents ? s_recent_documents[row].name : book->title;
    const int y = g.list_y + (int)row*g.row_height;
    recent_title_layout_t layout = recent_title_layout_role(name, HOME_DOCUMENT_WIDTH-36, UI_TEXT_BODY, 1);
    const int title_h = layout.count*layout.line_height;
    const int top = y + (g.row_height-title_h-10)/2;
    draw_recent_title_layout(fb,&layout,HOME_DOCUMENT_X,top+layout.line_height/2,false);
    draw_recent_progress(fb,HOME_DOCUMENT_X,top+title_h+6,HOME_DOCUMENT_WIDTH-36,pct);
    ui_text_vc(fb,646,y+g.row_height/2,UI_TEXT_BODY,"›",EPD_DRAW_ALIGN_RIGHT,false);
}

static void draw_home_record(uint8_t *fb,unsigned slot) {
    home_geometry_t g=home_record_geometry(slot);
    SHELF_PERF_SCOPE(history_paint,SP_HOME_HISTORY_PAINT,(int)slot,0);
    ui_text_fixed_vc(fb,648,g.week_y,HOME_HEAT_LABEL_PX,UI_MSG("更多"),EPD_DRAW_ALIGN_RIGHT,false);
    const unsigned target_minutes=s_home_targets[slot];
    if (!s_reading_days_valid) {
        ui_text_vc(fb, UI_LOCK_WIDTH/2, home_widget_top(slot)+UI_HOME_MODULE_HEIGHT/2, 22, UI_MSG("完成日期与时间设置后显示阅读记录"), EPD_DRAW_ALIGN_CENTER, false);
    } else {
        static const char *const weekdays[] = {"MON", "TUE", "WED", "THU", "FRI", "SAT", "SUN"};
        for (int col = 0; col < 7; ++col)
            ui_text_fixed_vc(fb, g.col_x + col * g.col_step, g.week_y, HOME_HEAT_LABEL_PX, weekdays[col], EPD_DRAW_ALIGN_CENTER, false);
        for (int row = 0; row < HOME_HEAT_ROWS; ++row) {
            int month = home_heatmap_row_month(s_reading_end_day, row);
            if (month >= 0) ui_text_fixed_vc(fb, g.month_x, g.grid_y+HOME_HEAT_CELL/2+row*g.row_step, HOME_HEAT_LABEL_PX, home_months[month], EPD_DRAW_ALIGN_RIGHT, false);
            for (int col = 0; col < HOME_HEAT_COLS; ++col) {
                EpdRect cell = home_heatmap_cell(g, col, row);
                int index = home_heatmap_history_index(s_reading_end_day, row, col);
                uint8_t gray=index>=0?home_heatmap_gray(s_reading_days[index],target_minutes):0xff;
                if (index < 0 || !s_reading_days[index]) {
                    // 未阅读与未来日期统一浅框白底，短路条件避免索引未来历史。/ Unread and future dates share a faint white cell; short-circuit before indexing future history.
                    epd_fill_rect(cell, 0xdd, fb);
                    epd_fill_rect(ui_inset_rect(cell, 2), UI_GRAY_WHITE, fb);
                } else {
                    epd_fill_rect(cell, gray, fb);
                }
                if(index>=0&&s_reading_days[index]>=target_minutes*60)home_heatmap_check(fb,cell);
                if(home_heatmap_cell_month(s_reading_end_day,row,col)>=0){
                    // 左上四分之一放月初数字；深于中灰时反白，与真实格子底色混合。/ Place the month-start digit in the upper-left quarter; reverse below mid-gray and blend against the actual fill.
                    ui_text_fixed_vc_gray(fb,cell.x+11,cell.y+11,24,"1",EPD_DRAW_ALIGN_CENTER,
                        gray<0x88?UI_INK_WHITE:UI_INK_BLACK,gray>>4);
                }
                if (index == 29) epd_fill_rect((EpdRect){cell.x+14,cell.y+cell.height+HOME_HEAT_TODAY_GAP,
                                                        16,HOME_HEAT_TODAY_HEIGHT},UI_GRAY_BLACK,fb);
            }
        }
    }
}

static void render(app_ctx_t *ctx, uint8_t *fb) {
    s_cover_refresh = (EpdRect){0};
    SHELF_PERF_SCOPE(nav_render_perf,SP_NAV_RENDER,0,s_history_open);
    if(s_history_open){history_render(fb);return;}
    (void)ctx;
    ui_clear_page(fb);
    // 最近阅读分左右列，图书封面窄列、文档列表宽列。/ Recent reads use a narrow cover column and a wide document column.
    epd_fill_rect((EpdRect){0, 0, UI_LOCK_WIDTH, UI_NAV_TOP}, UI_GRAY_WHITE, fb);
    ui_nav_status(fb);
    home_geometry_t g=home_geometry();
    epd_fill_rect((EpdRect){36,g.recent_rule,612,2},0x68,fb);
    if (s_home_load != HOME_READY) {
        ui_text_vc(fb,UI_LOCK_WIDTH/2,(g.list_y+g.content_end)/2,UI_TEXT_BODY,UI_MSG("加载中"),EPD_DRAW_ALIGN_CENTER,false);
    } else {
        draw_featured_book(fb,g);
        epd_fill_rect((EpdRect){240,g.list_y,2,g.rows*g.row_height+1},0x68,fb);
        for(int i=1;i<g.rows;++i)epd_fill_rect((EpdRect){HOME_DOCUMENT_X,g.list_y+i*g.row_height,HOME_DOCUMENT_WIDTH,1},0x88,fb);
        for (size_t i=0; i<(size_t)g.rows && recent_list_path(i); ++i) draw_recent_row(fb,g,i);
        if(!recent_list_path(0))draw_recent_title(fb,s_has_documents?UI_MSG("暂无阅读文档"):UI_MSG("暂无其他阅读图书"),HOME_DOCUMENT_X,g.list_y+g.row_height/2,HOME_DOCUMENT_WIDTH-36,false);
    }
    for(unsigned slot=0;slot<HOME_WIDGET_SLOT_COUNT;++slot){
        switch(s_home_widgets[slot]){
        case HOME_WIDGET_BANNER: draw_home_banner(fb,slot);break;
        case HOME_WIDGET_READING: draw_home_record(fb,slot);break;
        case HOME_WIDGET_CALENDAR:
            draw_home_calendar(fb,home_widget_top(slot),s_home_calendar_sunday[slot],s_home_calendar_show_lunar[slot]);
            break;
        default: break;
        }
    }
    bool edge=(s_home_widgets[0]==HOME_WIDGET_BANNER&&s_home_banner_config[0].mode)||
              (s_home_widgets[1]==HOME_WIDGET_BANNER&&s_home_banner_config[1].mode);
    epd_fill_rect((EpdRect){edge?0:36,HOME_RECORD_TOP,edge?UI_LOCK_WIDTH:612,2},0x68,fb);

    ui_nav_draw(fb, 0);
    if(s_calendar_editor>=0)draw_home_calendar_editor(fb);
    if (ui_standard_font_visible(STANDARD_FONT_HOME) || ui_standard_font_visible(STANDARD_DICTIONARY_HOME))
        ui_standard_font_draw(fb);
}

static bool present(app_ctx_t *ctx, app_redraw_t redraw) {
    if (redraw == APP_REDRAW_NONE) return true;
    if (redraw != APP_REDRAW_AREA) render(ctx, ctx->fb);
    EpdRect midtone = s_cover_refresh;
    if (midtone.width && (ui_standard_font_visible(STANDARD_FONT_HOME) ||
        ui_standard_font_visible(STANDARD_DICTIONARY_HOME) ||
        !display_area_changed(ctx->hl,ui_rotate_rect_to_fb(midtone)))) midtone = (EpdRect){0};
    s_cover_refresh = (EpdRect){0};
    SHELF_PERF_SCOPE(nav_output_perf,SP_NAV_OUTPUT,0,redraw|((redraw==APP_REDRAW_FULL||s_home_force_full_once)?256:0));
    if (redraw == APP_REDRAW_AREA) guard_draw_result(ctx->hl, midtone.width
        ? update_display_cover_frame(ctx->hl,s_area,(EpdRect){0},midtone,false)
        : update_display_area_with(ctx->hl, &E0470_WAVEFORM, MODE_GL16, s_area));
    else if (redraw == APP_REDRAW_FULL || s_home_force_full_once) {
        s_home_force_full_once = false;
        guard_draw_result(ctx->hl, update_display_home_clean(ctx->hl, redraw != APP_REDRAW_FULL));
    }
    else {
        EpdRect art = {0,UI_STATUS_HEIGHT & ~31,UI_LOCK_WIDTH,(UI_NAV_TOP & ~31)-(UI_STATUS_HEIGHT & ~31)};
        guard_draw_result(ctx->hl, midtone.width ? update_display_cover_frame(ctx->hl,art,ui_nav_rect(),midtone,true) :
            s_history_open ? update_display_navigation_page(ctx->hl,art,ui_nav_rect()) :
                             update_display_root_page(ctx->hl,art,ui_nav_rect()));
    }
    if (s_home_load != HOME_READY) s_home_next_ms = esp_timer_get_time()/1000 + 180;
    return true;
}

static void prepare_home_books(void) {
    SHELF_PERF_SCOPE(home_books,SP_HOME_BOOKS_PREPARE,0,0);
    read_pico_sd_info_t sd = {0};
    bool ready_at_entry = read_pico_sd_get_info(&sd) == ESP_OK && sd.mounted;
    unsigned store_revision = book_store_revision();
    uint32_t media_epoch = book_index_cache_epoch();
    esp_err_t sd_err = read_pico_sd_get_info(&sd);
    bool cache_matches = s_books_cache_valid && sd_err != ESP_ERR_NOT_FINISHED &&
                         s_cached_store_revision == book_store_revision() &&
                         s_home_title_revision == book_title_revision() &&
                         s_cached_sd_present == sd.present && s_cached_sd_mounted == sd.mounted &&
                         !strcmp(s_cached_books_dir, app_settings_books_dir());
    const unsigned progress = progress_kv_revision();
    bool progress_changed = s_home_progress_revision != progress;
    bool last_changed = false;
    if (cache_matches && progress_changed) {
        char last_path[BOOK_STORE_PATH_MAX] = {0};
        (void)book_progress_last_path(last_path, sizeof(last_path));
        last_changed = strcmp(last_path, s_cached_last_path) != 0;
    }
    if (cache_matches && !last_changed) {
        if (progress_changed) {
            refresh_progress();
            s_home_progress_revision = progress;
        }
        s_cover_next = 0;
        s_scan_pending = false;
        return;
    }
    memset(&s_current, 0, sizeof(s_current));
    memset(s_recent, 0, sizeof(s_recent));
    s_cover_next = 0;
    // 阅读记录换书时重建续读选择；TF 卡状态没变则无需再次探测。
    // Rebuild the featured book when the latest read changes without probing an unchanged card.
    s_scan_pending = !cache_matches;
    if (s_scan_pending) read_pico_sd_start_probe();
    scan_books();
    restore_cover_cache();
    if (ready_at_entry && sd_err == ESP_OK && sd.mounted) {
        // 已就绪的同一张卡在进页时已读完；晚到或变化的介质仍由 tick 补读。
        // Entry already scanned a stable, mounted card. Keep the deferred scan for late or changed media.
        read_pico_sd_info_t after = {0};
        bool stable = read_pico_sd_get_info(&after) == ESP_OK && after.present && after.mounted &&
                      store_revision == book_store_revision() && media_epoch == book_index_cache_epoch();
        s_scan_pending = !stable;
        if (stable) remember_scan_state(&after);
        else s_books_cache_valid = false;
    } else if (cache_matches || sd_err != ESP_ERR_NOT_FINISHED) {
        remember_scan_state(&sd);
    }
}
static void on_enter(app_ctx_t *ctx) {
#ifdef IFINK_NAV_HEATMAP_WHITE
    display_discard_home_heatmap();
#endif
    s_history_target_open=s_history_open=false;
    s_calendar_editor=-1;
    load_home_widgets();
    s_home_wake_banner=false;
    s_home_date_due_ms = ctx->now_ms + 1000;
    s_home_force_full_once = app_settings_home_full_refresh();
    {
        SHELF_PERF_SCOPE(home_history, SP_HOME_HISTORY_READ, 0, 0);
        s_reading_days_valid = book_reading_recent_days(s_reading_days, &s_reading_end_day);
    }
    if (!s_home_prepared_once) {
        // 先出首帧，再分段准备可延后的数据。/ Present first; prepare deferred content in separate idle ticks.
        if (s_home_load == HOME_READY) s_home_load = HOME_RECENTS;
        return;
    }
    refresh_recent_documents();
    prepare_quote_bitmap();
    prepare_home_books();
}

static bool advance_home_entry(void) {
    switch (s_home_load) {
        case HOME_RECENTS: {
            read_pico_sd_info_t sd = {0};
            if (read_pico_sd_get_info(&sd) == ESP_ERR_NOT_FINISHED) return false;
            refresh_recent_documents();
            s_home_banner_next=0;
            s_home_load = HOME_BANNER;
            break;
        }
        case HOME_BANNER: {
            while(s_home_banner_next<HOME_WIDGET_SLOT_COUNT&&s_home_widgets[s_home_banner_next]!=HOME_WIDGET_BANNER)
                ++s_home_banner_next;
            if(s_home_banner_next<HOME_WIDGET_SLOT_COUNT)prepare_banner(s_home_banner_next++);
            while(s_home_banner_next<HOME_WIDGET_SLOT_COUNT&&s_home_widgets[s_home_banner_next]!=HOME_WIDGET_BANNER)
                ++s_home_banner_next;
            if(s_home_banner_next==HOME_WIDGET_SLOT_COUNT)s_home_load=HOME_BOOKS;
            break;
        }
        case HOME_BOOKS:
            prepare_home_books();
            s_home_load = HOME_READY;
            s_home_prepared_once = true;
            break;
        case HOME_READY: return false;
    }
    return true;
}

static app_redraw_t finish_home_entry(app_ctx_t *ctx) {
    if (ctx->now_ms < s_home_next_ms || ctx->pressed || ctx->released || ctx->consumed ||
        !advance_home_entry()) return APP_REDRAW_NONE;
    if (s_home_load == HOME_READY) return APP_REDRAW_PAGE;
    s_home_next_ms = esp_timer_get_time()/1000 + 180;
    return APP_REDRAW_NONE;
}

void app_dashboard_prepare_wake(int64_t deadline_us) {
    if (s_home_load == HOME_READY || esp_timer_get_time() >= deadline_us) return;
    // 首帧前只读已有摘要，缺少摘要时仍由首页按原流程补建。
    // Use existing summaries before the first frame. Missing summaries are rebuilt by the normal Home path.
    if (!book_recent_index_get(false)) {
        if (esp_timer_get_time() < deadline_us) {
            prepare_quote_bitmap();
            s_home_wake_banner = true;
        }
        return;
    }
    while (esp_timer_get_time() < deadline_us && advance_home_entry()) {}
    s_home_wake_banner = s_home_load == HOME_BANNER || s_home_load == HOME_BOOKS;
    if (s_home_load == HOME_READY && esp_timer_get_time() < deadline_us)
        (void)prepare_featured_cover(false);
}

void app_dashboard_prepare_startup(int64_t deadline_us) {
    if (esp_timer_get_time() >= deadline_us) return;
    s_reading_days_valid = book_reading_recent_days(s_reading_days, &s_reading_end_day);
    app_dashboard_prepare_wake(deadline_us);
    if (s_home_load != HOME_READY || esp_timer_get_time() >= deadline_us) return;
    home_book_t *featured = s_current.path[0] ? &s_current : &s_recent[0];
    if (!featured->path[0] || featured->cover) return;
    (void)update_epub_title(featured, true);
    if (esp_timer_get_time() < deadline_us) (void)prepare_featured_cover(true);
}

static void on_media_lost(app_ctx_t *ctx) {
    ui_standard_font_media_changed(STANDARD_FONT_HOME,false);
    ui_standard_font_media_changed(STANDARD_DICTIONARY_HOME,false);
    (void)ctx;clear_quote_bitmap();
    clear_cover_cache();
    memset(&s_current, 0, sizeof(s_current));
    memset(s_recent, 0, sizeof(s_recent));
    s_books_cache_valid = false;
    if (!s_home_prepared_once) s_home_load = HOME_RECENTS;
    s_recent_document_count = 0;
    s_document_snapshot.valid=false;
    s_has_documents=false;
    memset(s_recent_documents, 0, sizeof(s_recent_documents));
}
static void on_media_ready(app_ctx_t *ctx) {
    ui_standard_font_media_changed(STANDARD_FONT_HOME,true);
    ui_standard_font_media_changed(STANDARD_DICTIONARY_HOME,true);
    (void)ctx;
    clear_quote_bitmap();
    load_home_widgets();
    if (!s_home_prepared_once) s_home_load = HOME_RECENTS;
    else prepare_quote_bitmap();
    s_books_cache_valid = false;
    s_scan_pending = true;
}

static bool refresh_home_date(int64_t now_ms) {
    if (now_ms < s_home_date_due_ms) return false;
    s_home_date_due_ms = now_ms + 1000;
    if (book_reading_local_day() == s_reading_end_day) return false;
    s_reading_days_valid = book_reading_recent_days(s_reading_days, &s_reading_end_day);
    return true;
}

static app_redraw_t on_tick(app_ctx_t *ctx) {
    const bool cover_idle = !ctx->pressed && !ctx->released && !ctx->consumed &&
        !ctx->request_app && !ctx->request_menu && !(ctx->touch && ctx->touch->touched);
    if (!cover_idle) book_cover_warm_tick(ctx->now_ms, false);
    if (ui_standard_font_visible(STANDARD_FONT_HOME) || ui_standard_font_visible(STANDARD_DICTIONARY_HOME))
        return ui_standard_font_tick(ctx);
    if(s_history_open||s_calendar_editor>=0)return APP_REDRAW_NONE;
    if (ctx->touch && ctx->touch->touched) return APP_REDRAW_NONE;
    if (s_home_load != HOME_READY) return finish_home_entry(ctx);
    if (refresh_home_date(ctx->now_ms)) return APP_REDRAW_PAGE;
    if (app_settings_standard_font_prompt_pending() && !ctx->pressed && !ctx->released && !ctx->consumed) {
        static int64_t next_font_check;
        if (ctx->now_ms >= next_font_check) {
            next_font_check = ctx->now_ms + 1500;
            standard_font_file_t file = standard_font_file();
            if (file == STANDARD_FONT_PRESENT) app_settings_dismiss_standard_font_prompt();
            if (file == STANDARD_FONT_MISSING) {
                ui_standard_font_open(STANDARD_FONT_HOME);
                return APP_REDRAW_PAGE;
            }
        }
    }
    if (!app_settings_standard_font_prompt_pending() && app_settings_dictionary_prompt_pending() &&
        !ctx->pressed && !ctx->released && !ctx->consumed) {
        static int64_t next_dictionary_check;
        if (ctx->now_ms >= next_dictionary_check) {
            next_dictionary_check = ctx->now_ms + 1500;
            standard_font_file_t file = standard_dictionary_file();
            if (file == STANDARD_FONT_PRESENT) app_settings_dismiss_dictionary_prompt();
            if (file == STANDARD_FONT_MISSING) {
                ui_standard_font_open(STANDARD_DICTIONARY_HOME);
                return APP_REDRAW_PAGE;
            }
        }
    }
    if (s_scan_pending) {
        read_pico_sd_info_t info = {0};
        if (read_pico_sd_get_info(&info) == ESP_ERR_NOT_FINISHED) return APP_REDRAW_NONE;
        s_scan_pending = false;
        if (info.mounted) {
            memset(&s_current, 0, sizeof(s_current));
            memset(s_recent, 0, sizeof(s_recent));
            s_cover_next = 0;
            scan_books();
            refresh_recent_documents();
            restore_cover_cache();
            remember_scan_state(&info);
            return APP_REDRAW_PAGE;
        }
        remember_scan_state(&info);
    }
    bool featured_title_changed = cover_idle && update_epub_title(s_current.path[0] ? &s_current : &s_recent[0], true);
    if (prepare_featured_cover(!featured_title_changed) || featured_title_changed) {
        SHELF_PERF_SCOPE(cover_paint,SP_NAV_RENDER,0,2);
        home_geometry_t g=home_geometry();
        s_area=(EpdRect){28,g.list_y,212,UI_NAV_TOP-g.list_y};
        epd_fill_rect(s_area,UI_GRAY_WHITE,ctx->fb);
        draw_featured_book(ctx->fb,g);
        return APP_REDRAW_AREA;
    }
    if (cover_idle && !s_has_documents && s_recent_title_row < (unsigned)home_geometry().rows) {
        const unsigned row = s_recent_title_row++;
        home_book_t *book = recent_book_row(row);
        if (book && update_epub_title(book, true)) {
            home_geometry_t g = home_geometry();
            s_area = (EpdRect){HOME_DOCUMENT_X,g.list_y+(int)row*g.row_height+1,HOME_DOCUMENT_WIDTH,g.row_height-1};
            epd_fill_rect(s_area,UI_GRAY_WHITE,ctx->fb);
            draw_recent_row(ctx->fb,g,row);
            return APP_REDRAW_AREA;
        }
    }
    book_recent_index_flush();
    if (cover_idle && !app_book_finish_startup_cover(ctx->now_ms)) {
        book_cover_warm_tick(ctx->now_ms, true);
    }
    return APP_REDRAW_NONE;
}

static app_redraw_t on_gesture(app_ctx_t *ctx, const ui_gesture_event_t *ev) {
    if (ui_standard_font_visible(STANDARD_FONT_HOME) || ui_standard_font_visible(STANDARD_DICTIONARY_HOME))
        return ui_standard_font_gesture(ctx,ev);
    if(s_history_open)return history_gesture(ctx,ev);
    if(s_calendar_editor>=0)return home_calendar_gesture(ev);
    if(ev->y0>=UI_STATUS_HEIGHT && ev->y0<HOME_RECENT_TOP) {
        const unsigned slot=(ev->y0-UI_STATUS_HEIGHT)/UI_HOME_MODULE_HEIGHT;
        if(ev->type==UI_GESTURE_LONG_PRESS){
            switch(s_home_widgets[slot]){
            case HOME_WIDGET_READING: history_show(slot);return APP_REDRAW_PAGE;
            case HOME_WIDGET_CALENDAR: s_calendar_editor=(int)slot;return APP_REDRAW_PAGE;
            case HOME_WIDGET_BANNER: app_device_settings_request_home_quote(slot);ui_nav_request(ctx,3);return APP_REDRAW_NONE;
            default: break;
            }
        }
        if(ev->type==UI_GESTURE_TAP&&s_home_widgets[slot]==HOME_WIDGET_READING&&
           ui_rect_hit(history_more_rect(home_record_geometry(slot)),ev->x0,ev->y0)){
            history_show(slot);return APP_REDRAW_PAGE;
        }
    }
    if (ev->type != UI_GESTURE_TAP) return APP_REDRAW_NONE;
    int tab = ui_nav_hit(ev->x0, ev->y0);
    if (tab >= 0) {
        if (tab == 1) app_book_request_shelf_from_home();
        ui_nav_request(ctx, tab);
        return APP_REDRAW_NONE;
    }
    home_geometry_t g=home_geometry();
    if (ev->x0 >= HOME_DOCUMENT_X && ev->x0 < 648 && ev->y0 >= g.list_y &&
        ev->y0 < g.list_y + g.rows*g.row_height) {
        size_t i = (ev->y0-g.list_y)/g.row_height;
        const char *path=recent_list_path(i);
        if (path && app_book_request_open_from_home(path))
            ui_nav_request(ctx, 1);
        return APP_REDRAW_NONE;
    }
    if (s_home_load == HOME_READY && ev->x0 >= 28 && ev->x0 < 216 && ev->y0 >= g.list_y && ev->y0 < UI_NAV_TOP) {
        home_book_t *featured = s_current.path[0] ? &s_current : &s_recent[0];
        if (featured->path[0] && app_book_request_open_from_home(featured->path)) ui_nav_request(ctx, 1);
        return APP_REDRAW_NONE;
    }
    return APP_REDRAW_NONE;
}
static app_redraw_t on_key(app_ctx_t *ctx, int key) {
    if (ui_standard_font_visible(STANDARD_FONT_HOME) || ui_standard_font_visible(STANDARD_DICTIONARY_HOME))
        return key==UI_KEY_2?ui_standard_font_back():APP_REDRAW_NONE;
    if(s_calendar_editor>=0){if(key!=UI_KEY_2)return APP_REDRAW_NONE;s_calendar_editor=-1;return APP_REDRAW_PAGE;}
    if(s_history_open){
        if(s_history_target_open)return key==UI_KEY_2?history_back():APP_REDRAW_NONE;
        if(key==UI_KEY_1)return history_turn(-1);
        if(key==UI_KEY_3)return history_turn(1);
        if(key==UI_KEY_2)return history_back();
    }
    // 首页是导航根页，返回停留在首页。/ Home is the navigation root; Back stays here.
    (void)ctx;
    (void)key;
    return APP_REDRAW_NONE;
}
static app_redraw_t on_key_long(app_ctx_t *ctx,int key) {
    if (ui_standard_font_visible(STANDARD_FONT_HOME) || ui_standard_font_visible(STANDARD_DICTIONARY_HOME))
        return key==UI_KEY_2?ui_standard_font_back():APP_REDRAW_NONE;
    (void)ctx;
    if(key==UI_KEY_2&&s_calendar_editor>=0){s_calendar_editor=-1;return APP_REDRAW_PAGE;}
    if (key != UI_KEY_2 || !s_history_open) return APP_REDRAW_NONE;
    s_history_target_open = s_history_open = false;
    return APP_REDRAW_PAGE;
}
static bool no_menu_handle(app_ctx_t *ctx) { (void)ctx; return false; }
static bool home_prevent_idle_sleep(app_ctx_t *ctx) { (void)ctx; return standard_font_status().busy; }
static void home_before_lock(app_ctx_t *ctx) {
    (void)ctx;
    ui_standard_font_interrupt(STANDARD_FONT_HOME);
    ui_standard_font_interrupt(STANDARD_DICTIONARY_HOME);
}
static EpdRect area_hint(app_ctx_t *ctx) { (void)ctx; return s_area; }

const app_desc_t app_dashboard = {
    .title = UI_MSG("首页 Home"), .detail = UI_MSG("最近阅读与四周阅读记录"), .enter_full = false,
    .owns_keys = true, .menu_handle_enabled = no_menu_handle,
    .prevent_idle_sleep = home_prevent_idle_sleep, .on_before_lock = home_before_lock,
    .on_enter = on_enter, .on_exit=home_exit, .on_media_lost = on_media_lost, .on_media_ready = on_media_ready,
    .render = render, .present = present, .on_tick = on_tick,
    .on_gesture = on_gesture, .on_key = on_key, .on_key_long=on_key_long, .defer_middle_short=true, .area_hint = area_hint,
};
