/* SPDX-License-Identifier: Apache-2.0 */
#pragma once

#include "document_store.h"
#include "html_text.h"
#include <stdio.h>
#include <string.h>

#define BOOK_EXCERPTS_ROOT "/sdcard/excerpts"
#define BOOK_EXCERPT_TEXT_MAX (8 * 1024)
#define BOOK_EXCERPT_SOURCE_MARK "<!-- if-ink-excerpts:1 "
#define BOOK_EXCERPT_RECORD_MARK "<!-- if-ink-excerpt:1 "

typedef struct {
    unsigned chapter;
    size_t offset;
    uint32_t context;
    unsigned section_chapter, ordinal;
    size_t section_offset;
    char label[192], date[11];
    char text[BOOK_EXCERPT_TEXT_MAX + 1];
} book_excerpt_t;

static inline bool book_excerpt_path(const char *path) {
    return path && !strncmp(path, BOOK_EXCERPTS_ROOT "/", sizeof(BOOK_EXCERPTS_ROOT));
}

esp_err_t book_excerpt_list(const char *source, size_t first, book_excerpt_t *out,
                            size_t capacity, size_t *total);
esp_err_t book_excerpt_save(const char *source, const book_excerpt_t *entry);
esp_err_t book_excerpt_replace(const char *source, size_t index, const book_excerpt_t *expected,
                              const book_excerpt_t *replacement);
esp_err_t book_excerpt_delete(const char *source, size_t index, const book_excerpt_t *expected);
esp_err_t book_excerpt_at(const char *source, size_t chapter, const char *text, size_t length,
                         size_t hit, size_t *index, book_excerpt_t *out);
/// 只返回当前章节可核实的摘录范围，已排序并合并。/ Return verified ranges for the current chapter, sorted and merged.
esp_err_t book_excerpt_chapter_ranges(const char *source, size_t chapter, const char *text, size_t length,
                                      book_text_range_t **ranges, size_t *count, bool *archive_exists);
esp_err_t book_excerpt_documents(document_entry_t **entries, size_t *count);
// File starts at offset zero. Unmanaged input returns ESP_ERR_NOT_SUPPORTED and rewinds.
esp_err_t book_excerpt_document_load(FILE *file, html_text_t *text);
esp_err_t book_excerpt_document_set_pinned(const char *path, bool pinned);
esp_err_t book_excerpt_document_delete(const char *path);
bool book_excerpt_original_path(const char *archive, char *out, size_t capacity);
bool book_excerpt_sentence(const char *text, size_t len, size_t hit, size_t *start, size_t *end);
uint32_t book_excerpt_context(const char *text, size_t len, size_t start, size_t end);
bool book_excerpt_find(const char *text, size_t len, const book_excerpt_t *entry, size_t *offset);
