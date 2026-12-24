/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 *
 * 中文：文件管理与首页请求内容页打开指定文件。
 * English: File manager and home request a specific file in the content pages.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#ifdef IFINK_BLE_PAGER
#include "app.h"
bool app_book_bluetooth_page_ready(void);
app_redraw_t app_book_bluetooth_turn(app_ctx_t *ctx, int action);
void app_book_bluetooth_refresh_status(app_ctx_t *ctx);
bool app_device_settings_bluetooth_visible(void);
#endif

bool app_book_request_open(const char *path);
bool app_book_request_open_from_home(const char *path);
void app_book_request_shelf_from_home(void);
/// 利用现有索引和时间预算预热书架第一页。/ Preload the first shelf page using the existing index and a time budget.
void app_book_prepare_startup_covers(int64_t deadline_us);
void app_book_request_excerpts(void);
bool app_image_request_open(const char *path);
void app_files_request_folder(int folder);
/// 图片查看结束后，下一次文件页进入恢复原目录/页码。/ Restore the prior directory/page on the next Files entry after image viewing.
void app_files_request_image_return(void);
bool app_book_reader_body_visible(void);
bool app_book_reader_active(void);
bool app_book_landscape_visible(void);
/// 当前普通阅读会话可用于深睡续读的文件。/ File eligible for deep-sleep resume in the current reading session.
const char *app_book_sleep_resume_path(void);
bool app_book_draw_reading_cover(uint8_t *fb);
esp_err_t app_book_flush_pending(void);
/// 首页长按请求统一格言编辑；返回首页并独立于状态栏签名。/ Home requests quote editing, separate from the status signature.
void app_device_settings_request_home_quote(void);
bool app_device_settings_home_quote_requested(void);
