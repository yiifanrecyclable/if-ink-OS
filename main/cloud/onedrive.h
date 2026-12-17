/* SPDX-License-Identifier: Apache-2.0 */
#pragma once

#include "cloud_sync.h"

#define ONEDRIVE_URL_MAX 4096
#define ONEDRIVE_PATH_MAX 241
#define ONEDRIVE_ENTRY_MAX 96u

typedef bool (*onedrive_cancel_fn)(void);
typedef void (*onedrive_code_fn)(const char *code, const char *site);
typedef void (*onedrive_retry_fn)(void);

bool onedrive_available(void);
bool onedrive_linked(void);
void onedrive_folder(char folder[ONEDRIVE_PATH_MAX]);
esp_err_t onedrive_save_folder(const char *folder);
esp_err_t onedrive_unlink(void);
esp_err_t onedrive_authorize(onedrive_cancel_fn cancelled, onedrive_code_fn show_code);
void onedrive_close(void);
esp_err_t onedrive_list(const char *folder, bool folders, cloud_entry_t *entry, size_t *count,
                        int *http_status, onedrive_cancel_fn cancelled, onedrive_retry_fn retry);
esp_err_t onedrive_download_url(const char *folder, const char *path, const char *id,
                               char url[ONEDRIVE_URL_MAX], int *status, onedrive_cancel_fn cancelled,
                               onedrive_retry_fn retry);
esp_err_t onedrive_verify_file(const char *folder, const char *path, const char *id, const char *etag,
                               uint64_t expected, int *status, onedrive_cancel_fn cancelled,
                               onedrive_retry_fn retry);

/// 仅接受微软 Graph 返回的 HTTPS 下载地址。/ Accept Microsoft HTTPS download URLs returned by Graph.
bool onedrive_download_url_valid(const char *url);
