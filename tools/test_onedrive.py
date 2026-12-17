# SPDX-License-Identifier: Apache-2.0
"""Exercise the production Microsoft adapter with fake HTTPS, NVS, and elapsed time."""
from pathlib import Path
import json
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "main/cloud/onedrive.c"
CJSON = ROOT / "tools/simulator/vendor/cjson"
PREAMBLE = r'''
#include <assert.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "onedrive.h"
#include "cJSON.h"

#define IFINK_ONEDRIVE_CLIENT_ID "00000000-0000-0000-0000-000000000001"
#define MALLOC_CAP_SPIRAM 1
#define MALLOC_CAP_8BIT 2
#define HTTP_METHOD_GET 0
#define HTTP_METHOD_POST 1
#define NVS_READONLY 0
#define ESP_ERR_NOT_ALLOWED 0x7001
#define pdMS_TO_TICKS(ms) (ms)
typedef int nvs_handle_t;

static char saved_token[64], saved_folder[ONEDRIVE_PATH_MAX];
static bool cancel;
static unsigned requests, token_writes;
static int64_t clock_us;
static unsigned retries;
static void retry_notice(void) { ++retries; }
static void *heap_caps_malloc(size_t n, int caps) {
    assert(caps == (MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    return malloc(n);
}
static esp_err_t nvs_open(const char *ns, int mode, nvs_handle_t *out) {
    assert(!strcmp(ns, "rp_onedrive") && mode == NVS_READONLY);
    *out = 1;
    return ESP_OK;
}
static esp_err_t nvs_get_str(nvs_handle_t h, const char *key, char *out, size_t *len) {
    const char *s = !strcmp(key, "refresh") ? saved_token : saved_folder;
    assert(h == 1);
    if (!*s) return ESP_ERR_NOT_FOUND;
    const size_t size = strlen(s) + 1;
    if (out && *len < size) return ESP_ERR_INVALID_SIZE;
    if (out) memcpy(out, s, size);
    *len = size;
    return ESP_OK;
}
static void nvs_close(nvs_handle_t h) { assert(h == 1); }
static esp_err_t settings_storage_put_str(const char *ns, const char *key, const char *s) {
    assert(!strcmp(ns, "rp_onedrive"));
    if (!strcmp(key, "refresh")) { strcpy(saved_token, s); ++token_writes; }
    else { assert(!strcmp(key, "folder")); strcpy(saved_folder, s); }
    return ESP_OK;
}
static esp_err_t settings_storage_erase(const char *ns, const char *key) {
    assert(!strcmp(ns, "rp_onedrive"));
    *(!strcmp(key, "refresh") ? saved_token : saved_folder) = '\0';
    return ESP_OK;
}
bool document_store_safe_filename(const char *name) {
    return *name && !strchr(name, '/') && strcmp(name, "..");
}
bool document_store_hash_bytes(const void *data, size_t n, char out[65]) {
    (void)data; (void)n; (void)out; abort();
}
typedef enum { SYNC_FILE_UNSUPPORTED, SYNC_FILE_MARKDOWN } sync_file_kind_t;
static sync_file_kind_t sync_file_kind(const char *name) {
    return strstr(name, ".md") ? SYNC_FILE_MARKDOWN : SYNC_FILE_UNSUPPORTED;
}
static int64_t esp_timer_get_time(void) { return clock_us; }
static void vTaskDelay(int ticks) { clock_us += ticks * 1000; }
static bool cancelled(void) { return cancel; }
static void show_code(const char *code, const char *site) {
    assert(!strcmp(code, "ABCD1234") && !strcmp(site, "www.microsoft.com/link"));
}
static esp_err_t esp_crt_bundle_attach(void *arg) { (void)arg; return ESP_OK; }
#define HTTP_EVENT_ON_HEADER 1
typedef struct {
    int event_id;
    const char *header_key, *header_value;
    void *user_data;
} esp_http_client_event_t;
typedef struct {
    const char *url;
    int method;
    esp_err_t (*crt_bundle_attach)(void *);
    bool disable_auto_redirect;
    int timeout_ms, buffer_size, buffer_size_tx;
    esp_err_t (*event_handler)(esp_http_client_event_t *);
    void *user_data;
} esp_http_client_config_t;
typedef const struct exchange {
    const char *url, *form_field, *response;
    int status;
    const char *location;
} *esp_http_client_handle_t;
#define GRAPH "https://graph.microsoft.com/v1.0/"
#define AUTH "https://login.microsoftonline.com/consumers/oauth2/v2.0/"
#define LIST "/children?$select=id,name,size,eTag,createdDateTime,lastModifiedDateTime,folder,file&$top=24"
#define ITEM "?$select=eTag,size"
static const struct exchange exchanges[] = {
    {AUTH "devicecode", "scope=https%3A%2F%2Fgraph.microsoft.com%2FFiles.Read%20offline_access",
     "{\"user_code\":\"ABCD1234\",\"device_code\":\"device+=&\",\"verification_uri\":\"https://www.microsoft.com/link\",\"expires_in\":60,\"interval\":1}", 200, NULL},
    {AUTH "token", "device_code=device%2B%3D%26", "{\"error\":\"authorization_pending\"}", 400, NULL},
    {AUTH "token", "device_code=device%2B%3D%26", "{\"access_token\":\"mock-access\",\"refresh_token\":\"refresh+token\",\"expires_in\":3600}", 200, NULL},
    {GRAPH "me/drive/root" LIST, NULL, "{}", 503, NULL},
    {GRAPH "me/drive/root" LIST, NULL, "{\"value\":[{\"name\":\"Reading #1\",\"folder\":{}}]}", 200, NULL},
    {GRAPH "me/drive/root:/Reading%20%231:" LIST, NULL, "{\"value\":[{\"name\":\"note.md\",\"id\":\"item!1\",\"size\":6,\"file\":{},\"eTag\":\"v1\"},{\"name\":\"bad.exe\",\"size\":10,\"file\":{}}],\"@odata.nextLink\":\"" GRAPH "next\"}", 200, NULL},
    {GRAPH "next", NULL, "{\"value\":[", 200, NULL},
    {GRAPH "next", NULL, "{}", 401, NULL},
    {AUTH "token", "refresh_token=refresh%2Btoken", "{}", 503, NULL},
    {AUTH "token", "refresh_token=refresh%2Btoken", "{\"access_token\":\"mock-access\",\"refresh_token\":\"refresh+token\",\"expires_in\":3600}", 200, NULL},
    {GRAPH "next", NULL, "{\"value\":[{\"name\":\"other.md\",\"size\":42,\"file\":{}}]}", 200, NULL},
    {GRAPH "me/drive/items/item%211/content", NULL, "{}", 503, NULL},
    {GRAPH "me/drive/items/item%211/content", NULL, "", 302, "https://my.microsoftpersonalcontent.com/personal/mock/_layouts/15/download.aspx?tempauth=mock&UniqueId=1"},
    {GRAPH "me/drive/items/item%211" ITEM, NULL, "{\"eTag\":\"\\\"v1\\\"\",\"size\":6}", 200, NULL},
    {GRAPH "me/drive/items/item%211" ITEM, NULL, "{\"eTag\":\"v2\",\"size\":6}", 200, NULL},
    {GRAPH "me/drive/root:/Reading%20%231/attachments/note.png:/content", NULL, "", 302, "https://evil.invalid/data"},
    {GRAPH "me/drive/items/item%211/content", NULL, "", 404, NULL},
    {GRAPH "me/drive/root" LIST, NULL, "{\"value\":[],\"@odata.nextLink\":\"https://graph.microsoft.com.attacker.invalid/v1.0/next\"}", 200, NULL},
    {GRAPH "me/drive/root" LIST, NULL, "{}", 429, NULL},
    {GRAPH "me/drive/root:/Limit96:" LIST, NULL, LIST_96_JSON, 200, NULL},
    {GRAPH "me/drive/root:/Limit97:" LIST, NULL, LIST_97_JSON, 200, NULL},
    {AUTH "token", "refresh_token=refresh%2Btoken", "{\"access_token\":\"mock-access\",\"refresh_token\":\"refresh+token\",\"expires_in\":3600}", 200, NULL},
};
static bool bearer, body_read;
static esp_http_client_config_t active;
static esp_http_client_handle_t esp_http_client_init(const esp_http_client_config_t *config) {
    assert(requests < sizeof(exchanges) / sizeof(exchanges[0]));
    esp_http_client_handle_t server = &exchanges[requests++];
    assert(config->crt_bundle_attach && config->disable_auto_redirect && config->timeout_ms > 0);
    assert(!strcmp(config->url, server->url));
    assert(config->method == (server->form_field ? HTTP_METHOD_POST : HTTP_METHOD_GET));
    active = *config;
    bearer = body_read = false;
    return server;
}
static esp_err_t esp_http_client_set_header(esp_http_client_handle_t session, const char *key, const char *value) {
    if (!strcmp(key, "Authorization")) {
        assert(!session->form_field && !strcmp(value, "Bearer mock-access"));
        bearer = true;
    }
    return ESP_OK;
}
static esp_err_t esp_http_client_open(esp_http_client_handle_t server, int len) {
    assert((len > 0) == !!server->form_field);
    assert(bearer != !!server->form_field);
    return ESP_OK;
}
static int esp_http_client_write(esp_http_client_handle_t server, const char *body, int len) {
    assert(strstr(body, server->form_field));
    return len;
}
static int64_t esp_http_client_fetch_headers(esp_http_client_handle_t server) {
    if (active.event_handler && server->location) {
        esp_http_client_event_t event = {HTTP_EVENT_ON_HEADER, "Location", server->location, active.user_data};
        assert(active.event_handler(&event) == ESP_OK);
    }
    if (active.event_handler && (server->status == 503 || server->status == 429)) {
        const char *delay = server->status == 503 ? "2" : "11";
        esp_http_client_event_t event = {HTTP_EVENT_ON_HEADER, "Retry-After", delay, active.user_data};
        assert(active.event_handler(&event) == ESP_OK);
    }
    return strlen(server->response);
}
static int esp_http_client_get_status_code(esp_http_client_handle_t server) { return server->status; }
static bool esp_http_client_is_chunked_response(esp_http_client_handle_t server) { (void)server; return false; }
static int esp_http_client_read(esp_http_client_handle_t server, char *out, size_t max) {
    if (body_read) return 0;
    const size_t n = strlen(server->response);
    assert(n < max);
    memcpy(out, server->response, n);
    body_read = true;
    return n;
}
static bool esp_http_client_is_complete_data_received(esp_http_client_handle_t server) { return body_read && strcmp(server->response, "{\"value\":["); }
static void esp_http_client_cleanup(esp_http_client_handle_t server) { assert(server); }
'''

TEST = r'''
int main(void) {
    assert(onedrive_available() && !onedrive_linked());
    assert(onedrive_authorize(cancelled, show_code) == ESP_OK);
    assert(onedrive_linked() && token_writes == 1);
    cloud_entry_t entries[4];
    size_t count;
    int status;
    const int64_t root_start = clock_us;
    assert(onedrive_list("", true, entries, &count, &status, cancelled, retry_notice) == ESP_OK && count == 1);
    assert(status == 200 && retries == 1 && clock_us - root_start == 2000000);
    assert(!strcmp(entries[0].href, "Reading #1"));
    assert(onedrive_save_folder(entries[0].href) == ESP_OK);
    char folder[ONEDRIVE_PATH_MAX], url[ONEDRIVE_URL_MAX];
    onedrive_folder(folder);
    assert(!strcmp(folder, "Reading #1"));
    assert(onedrive_list(folder, false, entries, &count, &status, cancelled, retry_notice) == ESP_OK && count == 2);
    assert(status == 200 && retries == 4 && token_writes == 1);
    assert(!strcmp(entries[0].filename, "note.md") && !strcmp(entries[1].filename, "other.md"));
    assert(entries[0].bytes == 6 && !strcmp(entries[0].etag, "v1") && !strcmp(entries[0].remote_id, "item!1"));
    const char *id = entries[0].remote_id;
    const int64_t before = clock_us;
    const unsigned before_retries = retries;
    assert(onedrive_download_url(folder, entries[0].href, id, url, &status, cancelled, retry_notice) == ESP_OK);
    assert(status == 302 && retries == before_retries + 1 && clock_us - before == 2000000);
    assert(!strcmp(url, "https://my.microsoftpersonalcontent.com/personal/mock/_layouts/15/download.aspx?tempauth=mock&UniqueId=1"));
    assert(onedrive_verify_file(folder, entries[0].href, id, "v1", 6, &status, cancelled, retry_notice) == ESP_OK);
    assert(onedrive_verify_file(folder, entries[0].href, id, "v1", 6, &status, cancelled, retry_notice) == ESP_ERR_INVALID_CRC);
    assert(onedrive_download_url(folder, "attachments/note.png", NULL, url, &status, cancelled, retry_notice) == ESP_ERR_INVALID_RESPONSE);
    assert(onedrive_download_url(folder, entries[0].href, id, url, &status, cancelled, retry_notice) == ESP_ERR_NOT_FOUND);
    assert(status == 404 && retries == before_retries + 1);
    assert(onedrive_list("", true, entries, &count, &status, cancelled, retry_notice) == ESP_ERR_INVALID_RESPONSE && count == 0);
    assert(onedrive_list("", true, entries, &count, &status, cancelled, retry_notice) == ESP_ERR_TIMEOUT && count == 0);
    assert(status == 429 && retries == before_retries + 1);
    cloud_entry_t *full = calloc(ONEDRIVE_ENTRY_MAX, sizeof(*full));
    assert(full);
    assert(onedrive_list("Limit96", false, full, &count, &status, cancelled, retry_notice) == ESP_OK);
    assert(count == ONEDRIVE_ENTRY_MAX && !strcmp(full[count - 1].filename, "note-95.md"));
    assert(onedrive_list("Limit97", false, full, &count, &status, cancelled, retry_notice) == ESP_ERR_INVALID_SIZE);
    assert(count == ONEDRIVE_ENTRY_MAX);
    free(full);
    assert(!onedrive_download_url_valid("https://files.1drv.com.attacker.invalid/a"));
    assert(!onedrive_download_url_valid("https://host.1drv.com@attacker.invalid/a"));
    assert(!onedrive_download_url_valid("http://files.1drv.com/a"));
    assert(onedrive_download_url_valid("https://public.dm.files.1drv.com/data"));
    assert(!onedrive_download_url_valid("https://my.microsoftpersonalcontent.com.attacker.invalid/data"));
    assert(!onedrive_download_url_valid("https://my.microsoftpersonalcontent.com@attacker.invalid/data"));
    const char nul_json[] = "{\"test\":\"x\\u0000z\"}";
    assert(!json_valid_depth(nul_json, sizeof(nul_json) - 1));
    onedrive_close();
    assert(onedrive_open(cancelled, retry_notice) == ESP_OK && token_writes == 1);
    cancel = true;
    assert(onedrive_list("", false, entries, &count, &status, cancelled, retry_notice) == ESP_ERR_INVALID_STATE);
    assert(requests == sizeof(exchanges) / sizeof(exchanges[0]));
    onedrive_close();
    assert(onedrive_unlink() == ESP_OK && !onedrive_linked());
    puts("PASS: device authorization, token refresh/reuse, folder selection, Graph pagination and 96-entry limit, truncated response retry, HTTP 401 token refresh, Retry-After, /content redirects, version checks, CDN URL boundary and cancellation");
}
'''
def listing_response(count):
    items = [{"name": f"note-{i:02}.md", "size": 6, "file": {}} for i in range(count)]
    return json.dumps(json.dumps({"value": items}))

PREAMBLE = PREAMBLE.replace("LIST_96_JSON", listing_response(96)).replace("LIST_97_JSON", listing_response(97))
production = SOURCE.read_text().split("#ifndef IFINK_ONEDRIVE_CLIENT_ID", 1)
with tempfile.TemporaryDirectory(prefix="ifink-onedrive-") as directory:
    tmp = Path(directory)
    (tmp / "test.c").write_text(PREAMBLE + "#ifndef IFINK_ONEDRIVE_CLIENT_ID" + production[1] + TEST)
    subprocess.run(
        ["cc", "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-Wno-deprecated-declarations",
         "-fsanitize=address,undefined",
         "-I", str(ROOT / "tools/simulator/include"), "-I", str(ROOT / "main/cloud"),
         "-I", str(ROOT / "main/book"), "-I", str(CJSON),
         str(tmp / "test.c"), str(CJSON / "cJSON.c"), str(ROOT / "main/cloud/cloud_protocol.c"),
         "-lm", "-o", str(tmp / "test")], check=True
    )
    subprocess.run([str(tmp / "test")], check=True)
