/* SPDX-License-Identifier: Apache-2.0
 * 中文：个人 OneDrive 设备码登录与 Graph 只读文件访问。
 * English: Personal OneDrive device-code sign-in and read-only Microsoft Graph access.
 */
#include "onedrive.h"

#include "cJSON.h"
#include "document_store.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "settings_storage.h"
#include "sync_file_policy.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#ifndef IFINK_ONEDRIVE_CLIENT_ID
#define IFINK_ONEDRIVE_CLIENT_ID ""
#endif
#define OD_NAMESPACE "rp_onedrive"
#define OD_AUTH "https://login.microsoftonline.com/consumers/oauth2/v2.0/"
#define OD_GRAPH "https://graph.microsoft.com/v1.0/"
#define OD_SCOPE "https%3A%2F%2Fgraph.microsoft.com%2FFiles.Read%20offline_access"
#define OD_TOKEN_CAP 3800
#define OD_JSON_CAP (24 * 1024)
#define OD_RESULT_LIMIT 128

static char *s_access;
static int64_t s_access_deadline;

static void wipe(char *buffer, size_t length) {
    volatile char *p = buffer;
    while (length--) *p++ = 0;
}

bool onedrive_available(void) { return sizeof(IFINK_ONEDRIVE_CLIENT_ID) > 1; }

bool onedrive_linked(void) {
    nvs_handle_t handle;
    if (nvs_open(OD_NAMESPACE, NVS_READONLY, &handle) != ESP_OK) return false;
    size_t bytes = 0;
    esp_err_t e = nvs_get_str(handle, "refresh", NULL, &bytes);
    nvs_close(handle);
    return e == ESP_OK && bytes > 1 && bytes <= OD_TOKEN_CAP;
}

void onedrive_folder(char folder[ONEDRIVE_PATH_MAX]) {
    folder[0] = '\0';
    nvs_handle_t handle;
    if (nvs_open(OD_NAMESPACE, NVS_READONLY, &handle) != ESP_OK) return;
    size_t bytes = ONEDRIVE_PATH_MAX;
    esp_err_t e = nvs_get_str(handle, "folder", folder, &bytes);
    nvs_close(handle);
    if (e != ESP_OK || !bytes || bytes > ONEDRIVE_PATH_MAX || folder[bytes - 1] ||
        (*folder && !cloud_relative_path(folder))) folder[0] = '\0';
}

esp_err_t onedrive_save_folder(const char *folder) {
    if (!folder || (*folder && !cloud_relative_path(folder))) return ESP_ERR_INVALID_ARG;
    return settings_storage_put_str(OD_NAMESPACE, "folder", folder);
}

esp_err_t onedrive_unlink(void) {
    esp_err_t e = settings_storage_erase(OD_NAMESPACE, "refresh");
    return e == ESP_OK ? settings_storage_erase(OD_NAMESPACE, "folder") : e;
}

static bool encode_form(const char *value, char *out, size_t cap) {
    static const char hex[] = "0123456789ABCDEF";
    size_t used = 0;
    for (const unsigned char *p = (const unsigned char *)value; *p; ++p) {
        bool plain = (*p >= '0' && *p <= '9') || (*p >= 'a' && *p <= 'z') ||
            (*p >= 'A' && *p <= 'Z') || *p == '-' || *p == '.' || *p == '_' || *p == '~';
        if (used + (plain ? 1u : 3u) >= cap) return false;
        if (plain) out[used++] = (char)*p;
        else {
            out[used++] = '%';
            out[used++] = hex[*p >> 4];
            out[used++] = hex[*p & 15];
        }
    }
    out[used] = 0;
    return true;
}

static const char *value(const cJSON *root, const char *key) {
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(root, key);
    return cJSON_IsString(item) ? item->valuestring : "";
}

// 限制 JSON 结构深度并禁止转义 NUL，避免截断路径或授权值。
// Bound JSON nesting and reject escaped NULs that would truncate paths or tokens.
static bool json_valid_depth(const char *text, size_t length) {
    unsigned depth = 0;
    bool string = false;
    for (size_t i = 0; i < length; ++i) {
        const char c = text[i];
        if (c == '\0') return false;
        if (string && c == '\\') {
            if (++i == length || !text[i]) return false;
            if (length - i >= 5 && !memcmp(text + i, "u0000", 5)) return false;
        } else if (c == '"') string = !string;
        else if (!string && (c == '[' || c == '{')) {
            if (++depth > 12) return false;
        } else if (!string && (c == ']' || c == '}')) {
            if (!depth) return false;
            --depth;
        }
    }
    return !depth && !string;
}

typedef struct {
    char *location;
    unsigned retry_seconds;
} download_headers_t;

static esp_err_t download_headers(esp_http_client_event_t *event) {
    if (event->event_id != HTTP_EVENT_ON_HEADER) return ESP_OK;
    download_headers_t *headers = event->user_data;
    if (headers->location && !strcasecmp(event->header_key, "Location")) {
        size_t n = strlen(event->header_value);
        if (n < ONEDRIVE_URL_MAX) memcpy(headers->location, event->header_value, n + 1);
        else headers->location[0] = 0;
    } else if (!strcasecmp(event->header_key, "Retry-After")) {
        char *end;
        unsigned long delay = strtoul(event->header_value, &end, 10);
        headers->retry_seconds = end == event->header_value || *end || delay > 10 ? 11 : (unsigned)delay;
    }
    return ESP_OK;
}

static esp_err_t request_http(const char *url, const char *body, const char *token,
                         int *status, cJSON **result, download_headers_t *headers,
                         onedrive_cancel_fn cancelled) {
    *status = 0;
    if (result) *result = NULL;
    if (cancelled()) return ESP_ERR_INVALID_STATE;
    char *text = result ? heap_caps_malloc(OD_JSON_CAP + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) : NULL;
    if (result && !text) return ESP_ERR_NO_MEM;
    const esp_http_client_config_t config = {
        .url = url, .method = body ? HTTP_METHOD_POST : HTTP_METHOD_GET,
        .crt_bundle_attach = esp_crt_bundle_attach, .disable_auto_redirect = true,
        .timeout_ms = 8000, .buffer_size = 2048, .buffer_size_tx = OD_TOKEN_CAP + 512,
        .event_handler = headers ? download_headers : NULL, .user_data = headers,
    };
    esp_http_client_handle_t client = esp_http_client_init(&config);
    esp_err_t e = client ? ESP_OK : ESP_ERR_NO_MEM;
    if (e == ESP_OK && token) {
        size_t cap = strlen(token) + sizeof("Bearer ");
        char *header = malloc(cap);
        if (!header) e = ESP_ERR_NO_MEM;
        else {
            snprintf(header, cap, "Bearer %s", token);
            e = esp_http_client_set_header(client, "Authorization", header);
            wipe(header, cap);
            free(header);
        }
    }
    if (e == ESP_OK) e = esp_http_client_set_header(client, "Accept-Encoding", "identity");
    if (e == ESP_OK && body)
        e = esp_http_client_set_header(client, "Content-Type", "application/x-www-form-urlencoded");
    int length = body ? (int)strlen(body) : 0;
    if (e == ESP_OK) e = esp_http_client_open(client, length);
    if (e == ESP_OK && length && esp_http_client_write(client, body, length) != length) e = ESP_FAIL;
    size_t used = 0;
    if (e == ESP_OK) {
        int64_t headers = esp_http_client_fetch_headers(client);
        if (headers < 0 && !esp_http_client_is_chunked_response(client)) e = ESP_FAIL;
        const int code = esp_http_client_get_status_code(client);
        *status = code > 0 ? code : 0;
    }
    while (result && e == ESP_OK && !cancelled() && used < OD_JSON_CAP) {
        const int received = esp_http_client_read(client, text + used, OD_JSON_CAP - used);
        if (received < 0) e = ESP_FAIL;
        if (received <= 0) break;
        used += (size_t)received;
    }
    if (cancelled()) e = ESP_ERR_INVALID_STATE;
    if (result && e == ESP_OK && !esp_http_client_is_complete_data_received(client))
        e = used == OD_JSON_CAP ? ESP_ERR_INVALID_SIZE : ESP_FAIL;
    if (client) esp_http_client_cleanup(client);
    if (result && e == ESP_OK) {
        text[used] = 0;
        if (json_valid_depth(text, used)) *result = cJSON_ParseWithLengthOpts(text, used + 1, NULL, true);
        if (!cJSON_IsObject(*result)) e = ESP_ERR_INVALID_RESPONSE;
    }
    if (text) wipe(text, used);
    free(text);
    if (result && e != ESP_OK) {
        cJSON_Delete(*result);
        *result = NULL;
    }
    return e;
}

static esp_err_t request(const char *url, const char *body, const char *token,
                         int *status, cJSON **result, onedrive_cancel_fn cancelled) {
    return request_http(url, body, token, status, result, NULL, cancelled);
}

static esp_err_t request_retry(const char *url, const char *body, const char *token,
                               int *status, cJSON **result, char *location,
                               onedrive_cancel_fn cancelled, onedrive_retry_fn retry) {
    esp_err_t e;
    for (unsigned attempt = 0; ; ++attempt) {
        download_headers_t headers = {.location = location, .retry_seconds = 1u << attempt};
        if (location) *location = 0;
        e = request_http(url, body, token, status, result, &headers, cancelled);
        const bool transport_error = (e == ESP_FAIL || e == ESP_ERR_TIMEOUT) &&
                                     (*status == 0 || *status == 200 || *status == 302);
        const bool temporary_status = *status == 408 || *status == 429 || *status == 500 ||
                                      *status == 502 || *status == 503 || *status == 504;
        if ((!transport_error && !temporary_status) || attempt == 2 || headers.retry_seconds > 10 || cancelled())
            break;
        if (result) {
            cJSON_Delete(*result);
            *result = NULL;
        }
        if (retry) retry();
        for (unsigned tick = 0; tick < headers.retry_seconds * 10 && !cancelled(); ++tick)
            vTaskDelay(pdMS_TO_TICKS(100));
    }
    return cancelled() ? ESP_ERR_INVALID_STATE : e;
}

static esp_err_t status_error(int status) {
    if (status == 401 || status == 403) return ESP_ERR_NOT_ALLOWED;
    if (status == 404) return ESP_ERR_NOT_FOUND;
    if (status == 408 || status == 429 || (status >= 500 && status <= 504)) return ESP_ERR_TIMEOUT;
    return ESP_ERR_INVALID_RESPONSE;
}

static esp_err_t token_request(const char *grant, const char *key, const char *secret,
                               const char *old_refresh, bool *pending, unsigned *interval,
                               onedrive_cancel_fn cancelled, onedrive_retry_fn retry) {
    const size_t cap = strlen(secret) * 3 + 256;
    char *form = malloc(cap);
    if (!form) return ESP_ERR_NO_MEM;
    int n = snprintf(form, cap, "client_id=%s&grant_type=%s&%s=", IFINK_ONEDRIVE_CLIENT_ID, grant, key);
    cJSON *response = NULL;
    int status = 0;
    esp_err_t e = ESP_ERR_INVALID_SIZE;
    if (n > 0 && (size_t)n < cap && encode_form(secret, form + n, cap - n)) {
        e = old_refresh ? request_retry(OD_AUTH "token", form, NULL, &status, &response, NULL, cancelled, retry)
                        : request(OD_AUTH "token", form, NULL, &status, &response, cancelled);
    }
    wipe(form, cap);
    free(form);
    const char *error = value(response, "error");
    const char *token = value(response, "access_token");
    const char *fresh = value(response, "refresh_token");
    if (e == ESP_OK && status == 200) {
        if (cancelled()) e = ESP_ERR_INVALID_STATE;
        else if (!*token || strlen(token) >= OD_TOKEN_CAP || strpbrk(token, "\r\n") ||
            strlen(fresh) >= OD_TOKEN_CAP || (!*fresh && !old_refresh))
            e = ESP_ERR_INVALID_RESPONSE;
        else {
            if (*fresh && (!old_refresh || strcmp(fresh, old_refresh)))
                e = settings_storage_put_str(OD_NAMESPACE, "refresh", fresh);
            if (e == ESP_OK) {
                onedrive_close();
                s_access = strdup(token);
                if (!s_access) e = ESP_ERR_NO_MEM;
                const cJSON *expires = cJSON_GetObjectItemCaseSensitive(response, "expires_in");
                if (s_access && cJSON_IsNumber(expires) && expires->valueint > 60)
                    s_access_deadline = esp_timer_get_time() + (int64_t)(expires->valueint - 60) * 1000000;
            }
        }
    } else if (e == ESP_OK && pending && (!strcmp(error, "authorization_pending") || !strcmp(error, "slow_down"))) {
        *pending = true;
        if (!strcmp(error, "slow_down") && *interval <= 55) *interval += 5;
    } else if (e == ESP_OK) {
        e = !strcmp(error, "invalid_grant") || !strcmp(error, "authorization_declined") ||
            !strcmp(error, "expired_token") ? ESP_ERR_NOT_ALLOWED : status_error(status);
    }
    if (*token) wipe((char *)token, strlen(token));
    if (*fresh) wipe((char *)fresh, strlen(fresh));
    cJSON_Delete(response);
    return e;
}

esp_err_t onedrive_authorize(onedrive_cancel_fn cancelled, onedrive_code_fn show_code) {
    if (!onedrive_available()) return ESP_ERR_NOT_SUPPORTED;
    int status;
    cJSON *response;
    esp_err_t e = request(OD_AUTH "devicecode", "client_id=" IFINK_ONEDRIVE_CLIENT_ID "&scope=" OD_SCOPE,
                          NULL, &status, &response, cancelled);
    if (e != ESP_OK) return e;
    const char *code = value(response, "user_code");
    const char *secret = value(response, "device_code");
    const char *verification = value(response, "verification_uri");
    const cJSON *delay = cJSON_GetObjectItemCaseSensitive(response, "interval");
    const cJSON *expires = cJSON_GetObjectItemCaseSensitive(response, "expires_in");
    unsigned interval = cJSON_IsNumber(delay) && delay->valueint > 0 && delay->valueint <= 60 ? delay->valueint : 5;
    if (status != 200) e = status_error(status);
    else if (!*code || strlen(code) > 16 || strspn(code, "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-") != strlen(code) ||
             !*secret || strlen(secret) >= OD_TOKEN_CAP ||
             (strcmp(verification, "https://www.microsoft.com/link") &&
              strcmp(verification, "https://microsoft.com/devicelogin") &&
              strcmp(verification, "https://www.microsoft.com/devicelogin")) ||
             !cJSON_IsNumber(expires) || expires->valueint < 1 || expires->valueint > 1800)
        e = ESP_ERR_INVALID_RESPONSE;
    if (e == ESP_OK) {
        show_code(code, verification + strlen("https://"));
        const int64_t deadline = esp_timer_get_time() / 1000 + (int64_t)expires->valueint * 1000;
        bool pending;
        do {
            const int64_t next = esp_timer_get_time() / 1000 + (int64_t)interval * 1000;
            while (!cancelled() && esp_timer_get_time() / 1000 < next && esp_timer_get_time() / 1000 < deadline)
                vTaskDelay(pdMS_TO_TICKS(100));
            if (cancelled()) { e = ESP_ERR_INVALID_STATE; break; }
            if (esp_timer_get_time() / 1000 >= deadline) { e = ESP_ERR_TIMEOUT; break; }
            pending = false;
            e = token_request("urn%3Aietf%3Aparams%3Aoauth%3Agrant-type%3Adevice_code",
                              "device_code", secret, NULL, &pending, &interval, cancelled, NULL);
        } while (e == ESP_OK && pending);
    }
    if (*secret) wipe((char *)secret, strlen(secret));
    cJSON_Delete(response);
    return e;
}

static esp_err_t onedrive_open(onedrive_cancel_fn cancelled, onedrive_retry_fn retry) {
    if (cancelled()) return ESP_ERR_INVALID_STATE;
    if (s_access && esp_timer_get_time() < s_access_deadline) return ESP_OK;
    onedrive_close();
    if (!onedrive_available()) return ESP_ERR_NOT_SUPPORTED;
    char *refresh = malloc(OD_TOKEN_CAP);
    if (!refresh) return ESP_ERR_NO_MEM;
    nvs_handle_t handle;
    esp_err_t e = nvs_open(OD_NAMESPACE, NVS_READONLY, &handle);
    if (e == ESP_OK) {
        size_t size = OD_TOKEN_CAP;
        e = nvs_get_str(handle, "refresh", refresh, &size);
        nvs_close(handle);
    }
    if (e == ESP_OK) e = token_request("refresh_token", "refresh_token", refresh, refresh, NULL, NULL, cancelled, retry);
    wipe(refresh, OD_TOKEN_CAP);
    free(refresh);
    return e;
}

void onedrive_close(void) {
    s_access_deadline = 0;
    if (!s_access) return;
    wipe(s_access, strlen(s_access));
    free(s_access);
    s_access = NULL;
}

static bool graph_url(const char *folder, const char *path, const char *suffix, char url[ONEDRIVE_URL_MAX]) {
    char parent[724] = "", leaf[724] = "";
    if ((*folder && !cloud_encode_path(folder, parent, sizeof(parent))) ||
        (*path && !cloud_encode_path(path, leaf, sizeof(leaf)))) return false;
    int length;
    if (!*folder && !*path) length = snprintf(url, ONEDRIVE_URL_MAX, OD_GRAPH "me/drive/root%s", suffix);
    else {
        length = snprintf(url, ONEDRIVE_URL_MAX, OD_GRAPH "me/drive/root:/%s%s%s:%s",
                          parent, *parent && *leaf ? "/" : "", leaf, suffix);
    }
    return length > 0 && length < ONEDRIVE_URL_MAX;
}

static esp_err_t graph_get(const char *url, char *location, cJSON **result, int *status,
                           onedrive_cancel_fn cancelled, onedrive_retry_fn retry) {
    if (result) *result = NULL;
    for (unsigned auth_attempt = 0; ; ++auth_attempt) {
        *status = 0;
        esp_err_t e = onedrive_open(cancelled, retry);
        if (e != ESP_OK) return e;
        e = request_retry(url, NULL, s_access, status, result, location, cancelled, retry);
        if (cancelled()) return ESP_ERR_INVALID_STATE;
        if (*status != 401 || auth_attempt != 0) {
            if (*status && *status != (location ? 302 : 200)) return status_error(*status);
            return e;
        }
        if (result) {
            cJSON_Delete(*result);
            *result = NULL;
        }
        onedrive_close();
        if (retry) retry();
    }
}

esp_err_t onedrive_list(const char *folder, bool folders, cloud_entry_t *catalog, size_t *count,
                        int *http_status, onedrive_cancel_fn cancelled, onedrive_retry_fn retry) {
    *count = 0;
    *http_status = 0;
    char *url = malloc(ONEDRIVE_URL_MAX);
    if (!url) return ESP_ERR_NO_MEM;
    esp_err_t e = graph_url(folder, "", "/children?$select=id,name,size,eTag,createdDateTime,lastModifiedDateTime,folder,file&$top=24", url)
        ? ESP_OK : ESP_ERR_INVALID_ARG;
    for (unsigned page = 0; e == ESP_OK && *url && !cancelled(); ++page) {
        if (page == OD_RESULT_LIMIT) { e = ESP_ERR_INVALID_SIZE; break; }
        cJSON *response;
        e = graph_get(url, NULL, &response, http_status, cancelled, retry);
        if (e != ESP_OK) {
            cJSON_Delete(response);
            break;
        }
        const cJSON *items = cJSON_GetObjectItemCaseSensitive(response, "value");
        if (e == ESP_OK && !cJSON_IsArray(items)) e = ESP_ERR_INVALID_RESPONSE;
        for (const cJSON *item = e == ESP_OK ? items->child : NULL; item; item = item->next) {
            const char *name = value(item, "name");
            const cJSON *folder_item = cJSON_GetObjectItemCaseSensitive(item, "folder");
            if (!document_store_safe_filename(name) || strlen(name) >= sizeof(catalog[0].name) ||
                (folders ? !cJSON_IsObject(folder_item) || !cloud_relative_path(name)
                         : !cJSON_IsObject(cJSON_GetObjectItemCaseSensitive(item, "file")) ||
                           sync_file_kind(name) == SYNC_FILE_UNSUPPORTED)) continue;
            const cJSON *size = cJSON_GetObjectItemCaseSensitive(item, "size");
            if (!folders && (!cJSON_IsNumber(size) || size->valuedouble < 0 ||
                             size->valuedouble > 9007199254740991.0)) continue;
            if (*count == ONEDRIVE_ENTRY_MAX) { e = ESP_ERR_INVALID_SIZE; break; }
            cloud_entry_t *entry = &catalog[(*count)++];
            const char *id = value(item, "id");
            if (strlen(id) < sizeof(entry->remote_id) && !strchr(id, '/') && cloud_relative_path(id)) strcpy(entry->remote_id, id);
            const char *tag = value(item, "eTag");
            if (strlen(tag) < sizeof(entry->etag)) strcpy(entry->etag, tag);
            strcpy(entry->name, name);
            strcpy(entry->filename, name);
            strcpy(entry->href, name);
            entry->bytes = folders ? 0 : (uint64_t)size->valuedouble;
            entry->selectable = true;
            if (!cloud_timestamp(value(item, "createdDateTime"), &entry->date_ms))
                cloud_timestamp(value(item, "lastModifiedDateTime"), &entry->date_ms);
        }
        const char *next = value(response, "@odata.nextLink");
        if (*next && (strncmp(next, OD_GRAPH, sizeof(OD_GRAPH) - 1) ||
                      strlen(next) >= ONEDRIVE_URL_MAX || strpbrk(next, "\r\n#\\")))
            e = ESP_ERR_INVALID_RESPONSE;
        if (e == ESP_OK) strcpy(url, next);
        cJSON_Delete(response);
    }
    free(url);
    return cancelled() ? ESP_ERR_INVALID_STATE : e;
}

bool onedrive_download_url_valid(const char *url) {
    if (strncmp(url, "https://", 8) || strpbrk(url, "\\ \r\n\t#")) return false;
    const char *host = url + 8;
    const char *path = strchr(host, '/');
    if (!path) return false;
    size_t length = path - host;
    if (!length || length > 253 || strspn(host, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789.-") != length)
        return false;
    // 个人 OneDrive 也通过这个域名分发文件。/ Personal OneDrive also serves file content on this host.
    const char personal_content[] = "my.microsoftpersonalcontent.com";
    if (length == sizeof(personal_content) - 1 && !strncasecmp(host, personal_content, length)) return true;
    const char *const suffixes[] = {".1drv.com", ".onedrive.live.com", ".storage.live.com", ".sharepoint.com"};
    for (size_t i = 0; i < sizeof(suffixes) / sizeof(suffixes[0]); ++i) {
        size_t suffix = strlen(suffixes[i]);
        if (length > suffix && !strncasecmp(path - suffix, suffixes[i], suffix)) return true;
    }
    return false;
}

// 列表已提供项目 ID 时用它定位文件，附件仍可按路径读取。
// Prefer drive item IDs from the listing; attachments can still be accessed by path.
static bool item_url(const char *folder, const char *path, const char *id, const char *suffix,
                     char url[ONEDRIVE_URL_MAX]) {
    if (!id || !*id) return graph_url(folder, path, suffix, url);
    char encoded[sizeof(((cloud_entry_t *)0)->remote_id) * 3];
    if (strchr(id, '/') || !cloud_encode_path(id, encoded, sizeof(encoded))) return false;
    int n = snprintf(url, ONEDRIVE_URL_MAX, OD_GRAPH "me/drive/items/%s%s", encoded, suffix);
    return n > 0 && n < ONEDRIVE_URL_MAX;
}

esp_err_t onedrive_download_url(const char *folder, const char *path, const char *id,
                               char url[ONEDRIVE_URL_MAX], int *status, onedrive_cancel_fn cancelled,
                               onedrive_retry_fn retry) {
    *status = 0;
    *url = 0;
    char *endpoint = malloc(ONEDRIVE_URL_MAX);
    if (!endpoint) return ESP_ERR_NO_MEM;
    esp_err_t e = item_url(folder, path, id, "/content", endpoint) ?
        graph_get(endpoint, url, NULL, status, cancelled, retry) : ESP_ERR_INVALID_ARG;
    free(endpoint);
    if (e == ESP_OK && !onedrive_download_url_valid(url)) e = ESP_ERR_INVALID_RESPONSE;
    return e;
}

esp_err_t onedrive_verify_file(const char *folder, const char *path, const char *id, const char *etag,
                               uint64_t expected, int *status, onedrive_cancel_fn cancelled,
                               onedrive_retry_fn retry) {
    *status = 0;
    char *endpoint = malloc(ONEDRIVE_URL_MAX);
    if (!endpoint) return ESP_ERR_NO_MEM;
    if (!item_url(folder, path, id, "?$select=eTag,size", endpoint)) {
        free(endpoint);
        return ESP_ERR_INVALID_ARG;
    }
    // 路径版项目详情没有尾冒号；/content 子资源仍使用冒号分隔。
    // Item-by-path metadata has no closing colon; /content retains the delimiter.
    char *query = strchr(endpoint, '?');
    if (query && query[-1] == ':') memmove(query - 1, query, strlen(query) + 1);
    cJSON *response;
    esp_err_t e = graph_get(endpoint, NULL, &response, status, cancelled, retry);
    free(endpoint);
    if (e == ESP_OK) {
        const cJSON *size = cJSON_GetObjectItemCaseSensitive(response, "size");
        const char *actual_tag = value(response, "eTag");
        if ((etag && *etag && strcmp(etag, actual_tag) && !cloud_etag_same(etag, actual_tag)) ||
            (expected != UINT64_MAX && (!cJSON_IsNumber(size) || size->valuedouble != (double)expected)))
            e = ESP_ERR_INVALID_CRC;
    }
    cJSON_Delete(response);
    return e;
}
