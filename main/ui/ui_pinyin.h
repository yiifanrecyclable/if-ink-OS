/* SPDX-License-Identifier: Apache-2.0
 * 基础单字及可选TF词组共用候选服务。/ Shared candidates: built-in characters plus optional TF phrases.
 */
#pragma once
#include <stddef.h>
#include <stdbool.h>
#define UI_PINYIN_WORD_BYTES 24
#define UI_INPUT_SYSTEM_DIR "/sdcard/system"
#define UI_INPUT_DICTIONARY_DIR UI_INPUT_SYSTEM_DIR "/ime"
#ifndef UI_INPUT_DICTIONARY_PATH
#define UI_INPUT_DICTIONARY_PATH UI_INPUT_DICTIONARY_DIR "/pinyin.ifdict"
#endif
#ifndef UI_INPUT_DICTIONARY_BACKUP
#define UI_INPUT_DICTIONARY_BACKUP UI_INPUT_DICTIONARY_DIR "/.pinyin.before"
#endif
typedef enum { INPUT_PACK_INVALID, INPUT_PACK_PINYIN, INPUT_PACK_BILINGUAL } input_pack_format_t;
input_pack_format_t ui_input_dictionary_format(const char *path);
#define UI_INPUT_DICTIONARY_VERSION_BYTES 24
bool ui_input_dictionary_version(const char *path, char out[UI_INPUT_DICTIONARY_VERSION_BYTES]);
bool ui_input_dictionary_version_parts(const char *version, unsigned parts[3]);
size_t ui_pinyin_candidates(const char *pinyin, char (*out)[UI_PINYIN_WORD_BYTES], size_t capacity, size_t skip,
                            bool include_phrases);
size_t ui_english_candidates(const char *prefix, char (*out)[UI_PINYIN_WORD_BYTES], size_t capacity, size_t skip);
