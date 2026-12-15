/* SPDX-License-Identifier: Apache-2.0 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
    STANDARD_FONT_NO_CARD, STANDARD_FONT_MISSING, STANDARD_FONT_PRESENT, STANDARD_FONT_CONFLICT,
} standard_font_file_t;

typedef enum {
    STANDARD_FONT_IDLE, STANDARD_FONT_DOWNLOADING, STANDARD_FONT_INSTALLED,
    STANDARD_FONT_CANCELLED, STANDARD_FONT_MEDIA_ERROR, STANDARD_FONT_NETWORK_ERROR,
    STANDARD_FONT_INVALID, STANDARD_FONT_WRITE_ERROR,
    STANDARD_FONT_CHECKING, STANDARD_FONT_CHECKED,
} standard_font_state_t;

typedef struct {
    standard_font_state_t state;
    unsigned percent;
    bool busy;
} standard_font_status_t;

standard_font_file_t standard_font_file(void);
bool standard_font_wifi_ready(void);
void standard_font_start(void);
unsigned standard_font_size(void);
void standard_font_cancel(void);
void standard_font_stop(void);
standard_font_file_t standard_dictionary_file(void);
typedef enum {
    DICTIONARY_ECDICT, DICTIONARY_CC_CEDICT, DICTIONARY_IF_ZH, DICTIONARY_WORDNET,
    DICTIONARY_PACKAGE_COUNT,
} dictionary_package_t;
const char *dictionary_package_name(dictionary_package_t package);
const char *dictionary_package_title(dictionary_package_t package);
const char *dictionary_package_source(dictionary_package_t package);
unsigned dictionary_package_size(dictionary_package_t package);
standard_font_file_t dictionary_package_file(dictionary_package_t package);
void dictionary_package_start(dictionary_package_t package);
standard_font_status_t dictionary_package_status(dictionary_package_t package);
standard_font_status_t standard_font_status(void);
standard_font_file_t input_dictionary_file(void);
void input_dictionary_check(void);
const char *input_dictionary_online_version(void);
unsigned input_dictionary_online_size(void);
void input_dictionary_start(void);
standard_font_status_t input_dictionary_status(void);
/// 已安装 TF 卡资源的变更序号。/ Revision of the installed TF card resources.
unsigned standard_resource_storage_revision(void);
