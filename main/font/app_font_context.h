/*
 * SPDX-License-Identifier: Apache-2.0
 *
 * 中文：系统与阅读使用独立保存的字体；页面边界切换活动字形。
 * English: System and reader fonts persist separately; page boundaries switch the active face.
 */
#pragma once
#include <stdbool.h>
#include "esp_err.h"
#include "book/content_language.h"

bool app_font_activate_system(void);
bool app_font_activate_reading(void);
/// 临时使用对应语言的阅读字体绘制释义，保留原文的语言和字体设置。/ Use the reading face for a definition without changing the book language or preference.
void app_font_activate_definition(bool english);
bool app_font_reading_active(void);
/// 恢复阅读面板借用系统字体之前的实际字体。/ Restore the effective reader face after controls borrow the system face.
void app_font_restore_reading(const char *path);
typedef enum { APP_FONT_READING, APP_FONT_SYSTEM } app_font_role_t;
esp_err_t app_font_save_choice(app_font_role_t role, bool english, const char *path);
esp_err_t app_font_save_current_reading_choice(const char *path);
const char *app_font_reading_choice(void);
void app_font_set_excerpt_reading(bool excerpt);
void app_font_set_reading_language(content_language_t language, bool localized_cover);
bool app_font_reading_face_supported(void);
const char *app_font_system_choice(void);
bool app_font_retry_active(void);
