/* SPDX-License-Identifier: Apache-2.0
 * 中文：跨启动的文档首屏索引，完整清单仍由文档扫描维护。
 * English: Cross-boot Documents first-page index. The catalog scan owns the complete list.
 */
#include "zlib.h"

#define DOCUMENT_PREVIEW_FILE "/sdcard/.readpico/doc-first.ifx"
#define DOCUMENT_PREVIEW_TEMP DOCUMENT_PREVIEW_FILE ".part"
#define DOCUMENT_PREVIEW_MAGIC UINT32_C(0x31504449)
enum { DOCUMENT_PREVIEW_ROWS = 12 };

typedef struct {
    char path[288], name[256], date[11];
    uint32_t size, recent;
    uint8_t pct, pinned, has_progress;
} document_preview_row_t;
typedef struct {
    uint64_t card;
    int64_t root_modified;
    uint32_t magic, order, total, count, checksum;
} document_preview_header_t;
static struct document_preview {
    uint32_t media, books, imports, titles, progress, order;
    int total, count;
    document_entry_t entries[DOCUMENT_PREVIEW_ROWS];
} *s_document_preview;
static int64_t s_document_reconcile_ms;

static bool document_preview_source(document_preview_header_t *source) {
    read_pico_sd_info_t card = {0};
    struct stat root;
    if (!record_store_ready() || read_pico_sd_get_info(&card) != ESP_OK || !card.mounted || !card.card_id ||
        stat(DOCUMENT_ROOT, &root) || !S_ISDIR(root.st_mode)) return false;
    source->card = card.card_id;
    source->root_modified = root.st_mtime;
    source->order = s_document_options.mode | (s_document_options.ascending ? 4u : 0u);
    return true;
}

static void discard_document_preview(void) {
    free(s_document_preview);
    s_document_preview = NULL;
}

static bool document_preview_visible(const app_ctx_t *ctx) {
    const struct document_preview *p = s_document_preview;
    return p && ctx->leaf == 0 && !s_excerpt_catalog && s_document_scan_pending &&
           record_store_ready() && p->media == record_store_media_epoch() &&
           p->books == book_store_revision() && p->imports == document_store_revision() &&
           p->titles == book_title_revision() && p->progress == progress_kv_revision() &&
           p->order == (s_document_options.mode | (s_document_options.ascending ? 4u : 0u));
}
static bool document_preview_matches_catalog(int rows) {
    if (document_visible_count() != (size_t)s_document_preview->total) return false;
    for (int i=0; i<rows; ++i) {
        const document_entry_t *entry = document_visible_at((size_t)i);
        const document_entry_t *old = i<s_document_preview->count ? &s_document_preview->entries[i] : NULL;
        if (!entry || !old) return entry==old;
        if (strcmp(entry->path,old->path) || strcmp(entry->name,old->name) || strcmp(entry->date,old->date) ||
            entry->pct!=old->pct || entry->pinned!=old->pinned || entry->cleanup_pending) return false;
    }
    return true;
}

static bool document_preview_entry(const document_preview_row_t *row, document_entry_t *entry) {
    if (!memchr(row->path, 0, sizeof(row->path)) || !memchr(row->name, 0, sizeof(row->name)) ||
        !memchr(row->date, 0, sizeof(row->date)) || !document_store_local_path(row->path) ||
        document_store_read_entry(row->path, entry) != ESP_OK || entry->size != row->size) return false;
    book_title_display(entry->path, entry->name, sizeof(entry->name));
    load_document_progress(entry);
    return !strcmp(entry->name, row->name) && !strcmp(entry->date, row->date) &&
           entry->pinned == row->pinned && entry->has_progress == row->has_progress &&
           entry->pct == row->pct && entry->recent == row->recent;
}

static bool document_preview_load(int64_t deadline_us) {
    document_preview_header_t source = {0}, header;
    if (!document_preview_source(&source) || !document_store_prepare_ready()) return false;
    FILE *file = fopen(DOCUMENT_PREVIEW_FILE, "rb");
    if (!file) return false;
    bool ok = fread(&header, sizeof(header), 1, file) == 1 && header.magic == DOCUMENT_PREVIEW_MAGIC &&
              header.card == source.card && header.root_modified == source.root_modified &&
              header.order == source.order && header.total <= INT_MAX &&
              header.count == (header.total < DOCUMENT_PREVIEW_ROWS ? header.total : DOCUMENT_PREVIEW_ROWS);
    if (!ok) { fclose(file); return false; }
    struct document_preview *preview = heap_caps_calloc(1, sizeof(*preview), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!preview) { fclose(file); return false; }
    preview->media = record_store_media_epoch();
    preview->books = book_store_revision();
    preview->imports = document_store_revision();
    preview->titles = book_title_revision();
    preview->progress = progress_kv_revision();
    preview->order = header.order;
    preview->total = (int)header.total;
    preview->count = (int)header.count;
    uint32_t checksum = (uint32_t)crc32(0, (const Bytef *)&header, offsetof(document_preview_header_t, checksum));
    for (unsigned i = 0; ok && i < header.count; ++i) {
        document_preview_row_t row;
        ok = esp_timer_get_time() < deadline_us && fread(&row, sizeof(row), 1, file) == 1 &&
             document_preview_entry(&row, &preview->entries[i]);
        if (ok) checksum = (uint32_t)crc32(checksum, (const Bytef *)&row, sizeof(row));
    }
    ok = ok && checksum == header.checksum && fgetc(file) == EOF && !ferror(file);
    if (fclose(file)) ok = false;
    if (!ok || !document_preview_source(&source) || header.card != source.card ||
        header.root_modified != source.root_modified || record_store_media_epoch() != preview->media) {
        free(preview);
        return false;
    }
    discard_document_preview();
    s_document_preview = preview;
    return true;
}

static void document_preview_save(void) {
    if (!s_document_snapshot_dirty || s_excerpt_catalog || !document_cache_current()) return;
    s_document_snapshot_dirty = false;
    document_preview_header_t header = {.magic = DOCUMENT_PREVIEW_MAGIC};
    if (s_document_count > INT_MAX || !document_preview_source(&header)) return;
    header.total = (uint32_t)s_document_count;
    header.count = header.total < DOCUMENT_PREVIEW_ROWS ? header.total : DOCUMENT_PREVIEW_ROWS;
    if (mkdir("/sdcard/.readpico", 0755) && errno != EEXIST) return;
    FILE *file = fopen(DOCUMENT_PREVIEW_TEMP, "wb");
    if (!file) return;
    bool ok = fwrite(&header, sizeof(header), 1, file) == 1;
    uint32_t checksum = (uint32_t)crc32(0, (const Bytef *)&header, offsetof(document_preview_header_t, checksum));
    for (unsigned i = 0; ok && i < header.count; ++i) {
        const document_entry_t *entry = &s_documents[i];
        if (entry->cleanup_pending) { ok = false; break; }
        document_preview_row_t row = {0};
        memcpy(row.path, entry->path, sizeof(row.path));
        memcpy(row.name, entry->name, sizeof(row.name));
        memcpy(row.date, entry->date, sizeof(row.date));
        row.size = entry->size;
        row.recent = entry->recent;
        row.pct = entry->pct;
        row.pinned = entry->pinned;
        row.has_progress = entry->has_progress;
        checksum = (uint32_t)crc32(checksum, (const Bytef *)&row, sizeof(row));
        ok = fwrite(&row, sizeof(row), 1, file) == 1;
    }
    header.checksum = checksum;
    ok = ok && !fseek(file, 0, SEEK_SET) && fwrite(&header, sizeof(header), 1, file) == 1 && !fflush(file);
    if (fclose(file)) ok = false;
    // 缓存是派生数据。断电或落盘失败时普通目录仍可重建。/ The derived index can be rebuilt after power loss or write failure.
    if (!(ok && document_cache_current() && (!unlink(DOCUMENT_PREVIEW_FILE) || errno == ENOENT) &&
          !rename(DOCUMENT_PREVIEW_TEMP, DOCUMENT_PREVIEW_FILE))) (void)unlink(DOCUMENT_PREVIEW_TEMP);
}
