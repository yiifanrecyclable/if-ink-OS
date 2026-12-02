/* SPDX-License-Identifier: Apache-2.0 */
#pragma once

#include <stdbool.h>
#include <stddef.h>

#ifndef DICTIONARY_DIR
#define DICTIONARY_DIR "/sdcard/dictionaries"
#endif
#define DICTIONARY_NAME_MAX 96
#define DICTIONARY_WORD_MAX 96
#define DICTIONARY_PRONUNCIATION_MAX 192
#define DICTIONARY_TEXT_MAX 1024

typedef enum {
    DICTIONARY_FOUND, DICTIONARY_NOT_FOUND, DICTIONARY_INVALID,
} dictionary_result_t;

typedef struct { size_t start, end; } dictionary_range_t;

bool dictionary_word_at(const char *text, size_t length, size_t offset,
                        char word[DICTIONARY_WORD_MAX]);
bool dictionary_word_range(const char *text, size_t length, size_t offset,
                           char word[DICTIONARY_WORD_MAX], dictionary_range_t *range);
bool dictionary_selection_key(const char *text, size_t length, dictionary_range_t range,
                              char word[DICTIONARY_WORD_MAX]);
bool dictionary_query_key(const char *text, char key[DICTIONARY_WORD_MAX], bool *chinese);
bool dictionary_mark_pinyin(char *definition, size_t capacity);
/// 提取方括号读音或旧版词典的独立拼音行。/ Extract a bracketed pronunciation or a legacy standalone pinyin line.
bool dictionary_take_pronunciation(char *definition, bool chinese,
                                   char pronunciation[DICTIONARY_PRONUNCIATION_MAX]);
static inline bool dictionary_english_letter(unsigned cp) {
    return (cp | 32u) >= 'a' && (cp | 32u) <= 'z';
}

static inline bool dictionary_han(unsigned cp) {
    return (cp >= 0x3400 && cp <= 0x4dbf) || (cp >= 0x4e00 && cp <= 0x9fff) ||
           (cp >= 0x20000 && cp <= 0x2ebef);
}

static inline bool dictionary_lookup_character(unsigned cp) {
    return dictionary_english_letter(cp) || dictionary_han(cp);
}
bool dictionary_valid(const char *path);
/// 按词头语言列出词典，按文件名顺序循环。/ Cycle dictionaries by filename within the requested headword language.
unsigned dictionary_catalog(const char *source, const char *after, char name[DICTIONARY_NAME_MAX]);
/// 优先使用用户指定的词典，其次选择翻译词典，再退回同语种词典。/ Prefer the saved title, then a translation dictionary, then a monolingual one.
void dictionary_default(const char *source, const char *preferred, char name[DICTIONARY_NAME_MAX]);
dictionary_result_t dictionary_lookup(const char *name, const char *word,
                                      char definition[DICTIONARY_TEXT_MAX]);
dictionary_result_t dictionary_lookup_at(const char *name, const char *text, size_t length,
    size_t offset, char word[DICTIONARY_WORD_MAX], char definition[DICTIONARY_TEXT_MAX]);
dictionary_result_t dictionary_lookup_range(const char *name, const char *text, size_t length,
    size_t offset, char word[DICTIONARY_WORD_MAX], char definition[DICTIONARY_TEXT_MAX],
    dictionary_range_t *range);
