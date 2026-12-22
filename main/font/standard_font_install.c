/* SPDX-License-Identifier: Apache-2.0 */
#include "standard_font_install.h"
#include "time_service.h"
#include "offline_dictionary.h"
#include "dictionary_catalog_assets.h"
#include "input_dictionary_asset.h"
#include "ui_pinyin.h"

#include <errno.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#include "cJSON.h"
#include "esp_timer.h"
#include "font_path_policy.h"
#include "read_pico_sd.h"
#include "read_pico_transfer.h"
#include "record_store_media.h"

#ifdef PICO_HOST_SIMULATOR
#include <CommonCrypto/CommonDigest.h>
#else
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "psa/crypto.h"
#define lstat stat
#endif

#define FONT_PATH APP_FONT_DIRECTORY "/" APP_FONT_BUNDLED_NAME
#define FONT_PART APP_FONT_DIRECTORY "/.ifink-standard-font.part"
#define INPUT_RELEASES "https://ifink.revcloud.top/resources/ime/"
enum { READ_BYTES = 4096, CARD_POLL_INTERVAL_US = 100000 };

typedef struct {
    const char *url, *fixture, *path, *temporary, *source, *version;
    unsigned bytes;
    const uint8_t *digest;
    bool dictionary, input_dictionary;
} resource_t;
// Identity of the original, unmodified OFL asset in assets/fonts.
static const uint8_t s_digest[32] = {
    0x09,0xf1,0x7d,0xee,0xa6,0x60,0xcd,0xd9,0xcc,0x2b,0xa1,0xe8,0xb9,0x0a,0xda,0xd1,
    0x8e,0xab,0xec,0xa7,0x3b,0x62,0xb3,0xc5,0xf7,0x6b,0x7e,0xc3,0xb6,0x1b,0x33,0xe0,
};
static const resource_t font_resource = {
    .url = "https://ifink.revcloud.top/resources/fonts/09f17deea660/" APP_FONT_BUNDLED_NAME,
    .fixture = "PICO_SIM_STANDARD_FONT_SOURCE", .path = FONT_PATH, .temporary = FONT_PART,
    .bytes = 10533840, .digest = s_digest,
};
static const resource_t input_resource = {
    .fixture = "PICO_SIM_INPUT_DICTIONARY_SOURCE",
    .path = UI_INPUT_DICTIONARY_PATH,
    .temporary = UI_INPUT_DICTIONARY_DIR "/.input.part",
    .input_dictionary = true,
};
static const resource_t dictionary_packages[] = DICTIONARY_CATALOG_RESOURCES;
_Static_assert(sizeof(dictionary_packages) / sizeof(dictionary_packages[0]) == DICTIONARY_PACKAGE_COUNT,
               "Dictionary resources must match their package IDs");
static atomic_bool s_running, s_cancelled;
static _Atomic(const resource_t *) s_resource;
static _Atomic unsigned s_bytes, s_total;
static atomic_uint s_storage_revision;
unsigned standard_resource_storage_revision(void) { return atomic_load(&s_storage_revision); }
static _Atomic standard_font_state_t s_state;
static bool s_check_input;
static struct {
    char version[UI_INPUT_DICTIONARY_VERSION_BYTES];
    char url[sizeof(INPUT_RELEASES) + 12 + sizeof("/pinyin.ifdict")];
    uint8_t digest[32];
    unsigned bytes;
} s_input_offer;

static bool card_ready(void) {
    read_pico_sd_info_t info = {0};
    return read_pico_sd_get_info(&info) == ESP_OK && info.present && info.mounted;
}

static standard_font_file_t resource_file(const resource_t *resource) {
    if (!card_ready()) return STANDARD_FONT_NO_CARD;
    struct stat st;
    if (lstat(resource->path, &st))
        return errno == ENOENT ? STANDARD_FONT_MISSING : STANDARD_FONT_CONFLICT;
    return S_ISREG(st.st_mode) && st.st_size == resource->bytes ? STANDARD_FONT_PRESENT : STANDARD_FONT_CONFLICT;
}

standard_font_file_t standard_font_file(void) { return resource_file(&font_resource); }
standard_font_file_t input_dictionary_file(void) {
    if (!card_ready()) return STANDARD_FONT_NO_CARD;
    struct stat st;
    if (!lstat(input_resource.path,&st))
        return S_ISREG(st.st_mode) && ui_input_dictionary_format(input_resource.path) != INPUT_PACK_INVALID ?
            STANDARD_FONT_PRESENT : STANDARD_FONT_CONFLICT;
    if (errno != ENOENT) return STANDARD_FONT_CONFLICT;
    return ui_input_dictionary_format(UI_INPUT_DICTIONARY_BACKUP) != INPUT_PACK_INVALID ?
        STANDARD_FONT_PRESENT : STANDARD_FONT_MISSING;
}

static standard_font_file_t dictionary_file(const resource_t *resource) {
    standard_font_file_t file = resource_file(resource);
    // 旧版中文词典仍可使用，下载使用新版目录。
    // Keep existing Chinese dictionary installs usable after changing the download catalog.
    if (file == STANDARD_FONT_CONFLICT && resource == &dictionary_packages[DICTIONARY_IF_ZH]) {
        struct stat st;
        if (!lstat(resource->path,&st) && S_ISREG(st.st_mode) && st.st_size == 7409924)
            file = STANDARD_FONT_PRESENT;
    }
    if (file == STANDARD_FONT_PRESENT && !dictionary_valid(resource->path))
        return STANDARD_FONT_CONFLICT;
    return file;
}
standard_font_file_t standard_dictionary_file(void) {
    if (!card_ready()) return STANDARD_FONT_NO_CARD;
    char name[DICTIONARY_NAME_MAX];
    return dictionary_catalog("en","",name) || dictionary_catalog("zh","",name) ?
        STANDARD_FONT_PRESENT : STANDARD_FONT_MISSING;
}

const char *dictionary_package_name(dictionary_package_t package) {
    return dictionary_packages[package].path + sizeof(DICTIONARY_DIR);
}

const char *dictionary_package_title(dictionary_package_t package) {
    static const char *const titles[DICTIONARY_PACKAGE_COUNT] = {
        [DICTIONARY_ECDICT] = "ECDICT 英汉词典",
        [DICTIONARY_CC_CEDICT] = "CC-CEDICT 汉英词典",
        [DICTIONARY_IF_ZH] = "IF简明中文词典",
        [DICTIONARY_WORDNET] = "普林斯顿英语词网 3.0",
    };
    return titles[package];
}

const char *dictionary_package_source(dictionary_package_t package) {
    return dictionary_packages[package].source;
}

unsigned dictionary_package_size(dictionary_package_t package) { return dictionary_packages[package].bytes; }
standard_font_file_t dictionary_package_file(dictionary_package_t package) {
    return dictionary_file(&dictionary_packages[package]);
}

bool standard_font_wifi_ready(void) {
    read_pico_transfer_status_t wifi = {0};
    read_pico_transfer_get_status(&wifi);
    return wifi.network_ready && wifi.mode == READ_PICO_TRANSFER_MODE_STA;
}

static standard_font_state_t transfer_state(uint32_t epoch) {
    if (atomic_load(&s_cancelled)) return STANDARD_FONT_CANCELLED;
    return epoch == record_store_media_epoch() ? STANDARD_FONT_DOWNLOADING : STANDARD_FONT_MEDIA_ERROR;
}

static standard_font_state_t check_card(uint32_t epoch, int64_t *next_card_poll) {
    standard_font_state_t state = transfer_state(epoch);
    if (state != STANDARD_FONT_DOWNLOADING) return state;
    // 每块仍检查取消和挂载代次。只节流需要 I²C 的物理检测。
    // Check cancellation and the media epoch on every chunk; limit only I2C detection.
    if (next_card_poll && esp_timer_get_time() < *next_card_poll) return state;
    if (!card_ready()) return STANDARD_FONT_MEDIA_ERROR;
    if (next_card_poll) *next_card_poll = esp_timer_get_time() + CARD_POLL_INTERVAL_US;
    return transfer_state(epoch);
}

static bool resource_can_install(const resource_t *resource) {
    standard_font_file_t file = resource->input_dictionary ? input_dictionary_file() : resource_file(resource);
    return file == STANDARD_FONT_MISSING || (resource->input_dictionary && file == STANDARD_FONT_PRESENT);
}

static bool read_input_release(char *body, size_t capacity) {
    size_t used = 0;
#ifdef PICO_HOST_SIMULATOR
    const char *fixture = getenv("PICO_SIM_INPUT_DICTIONARY_MANIFEST");
    if (!fixture) {
        const uint8_t digest[] = INPUT_DICTIONARY_SHA256;
        char sha[65];
        for (size_t i=0; i<sizeof(digest); ++i) snprintf(sha+2*i,3,"%02x",digest[i]);
        int n = snprintf(body,capacity,"{\"version\":\"%s\",\"bytes\":%u,\"sha256\":\"%s\"}",
                         INPUT_DICTIONARY_VERSION,INPUT_DICTIONARY_BYTES,sha);
        return n > 0 && (size_t)n < capacity;
    }
    FILE *file = fopen(fixture,"rb");
    if (!file) return false;
    used = fread(body,1,capacity,file);
    bool complete = !ferror(file) && feof(file);
    fclose(file);
#else
    const esp_http_client_config_t config = {
        .url = INPUT_RELEASES "latest.json", .crt_bundle_attach = esp_crt_bundle_attach,
        .timeout_ms = 2000, .disable_auto_redirect = true,
    };
    esp_http_client_handle_t http = esp_http_client_init(&config);
    if (!http) return false;
    bool complete = false;
    if (esp_http_client_set_header(http,"Accept-Encoding","identity") == ESP_OK &&
        esp_http_client_open(http,0) == ESP_OK) {
        int64_t length = esp_http_client_fetch_headers(http);
        int64_t deadline = esp_timer_get_time() + INT64_C(2000000);
        if (esp_http_client_get_status_code(http) == 200 && length > 0 && length < (int64_t)capacity &&
            !esp_http_client_is_chunked_response(http)) {
            while (used < (size_t)length && !atomic_load(&s_cancelled) && esp_timer_get_time() < deadline) {
                int count = esp_http_client_read(http,body+used,(int)((size_t)length-used));
                if (count <= 0) break;
                used += (size_t)count;
            }
            complete = used == (size_t)length && esp_http_client_is_complete_data_received(http);
        }
    }
    esp_http_client_cleanup(http);
#endif
    if (!complete || !used || used >= capacity || memchr(body,0,used)) return false;
    body[used] = 0;
    return true;
}

static standard_font_state_t check_input_release(void) {
    char body[384];
    s_input_offer.version[0] = 0;
    if (!read_input_release(body,sizeof(body))) return STANDARD_FONT_NETWORK_ERROR;
    cJSON *manifest = cJSON_ParseWithOpts(body,NULL,true);
    const cJSON *version = cJSON_GetObjectItemCaseSensitive(manifest,"version");
    const cJSON *bytes = cJSON_GetObjectItemCaseSensitive(manifest,"bytes");
    const cJSON *sha256 = cJSON_GetObjectItemCaseSensitive(manifest,"sha256");
    const char *hex = "0123456789abcdef";
    unsigned parts[3];
    bool valid = cJSON_IsString(version) && ui_input_dictionary_version_parts(version->valuestring,parts) &&
        cJSON_IsNumber(bytes) && bytes->valuedouble >= 80 && bytes->valuedouble <= 12808208 &&
        bytes->valuedouble == (unsigned)bytes->valuedouble &&
        cJSON_IsString(sha256) && strlen(sha256->valuestring) == 64 &&
        strspn(sha256->valuestring,hex) == 64;
    if (valid && !atomic_load(&s_cancelled)) {
        const char *sha = sha256->valuestring;
        for (size_t i=0; i<sizeof(s_input_offer.digest); ++i) {
            unsigned high = (unsigned)(strchr(hex,sha[2*i])-hex);
            unsigned low = (unsigned)(strchr(hex,sha[2*i+1])-hex);
            s_input_offer.digest[i] = (uint8_t)(high*16+low);
        }
        snprintf(s_input_offer.url,sizeof(s_input_offer.url),INPUT_RELEASES "%.12s/pinyin.ifdict",sha);
        strcpy(s_input_offer.version,version->valuestring);
        s_input_offer.bytes = (unsigned)bytes->valuedouble;
    }
    cJSON_Delete(manifest);
    return valid ? STANDARD_FONT_CHECKED : STANDARD_FONT_INVALID;
}

static bool replace_input_dictionary(const resource_t *resource,uint32_t epoch) {
    struct stat st;
    bool previous = !lstat(resource->path,&st);
    if (!previous && errno != ENOENT) return false;
    if (previous) {
        if (!S_ISREG(st.st_mode) || ui_input_dictionary_format(resource->path) == INPUT_PACK_INVALID ||
            (unlink(UI_INPUT_DICTIONARY_BACKUP) && errno != ENOENT) ||
            transfer_state(epoch) != STANDARD_FONT_DOWNLOADING ||
            rename(resource->path,UI_INPUT_DICTIONARY_BACKUP)) return false;
    }
    if (transfer_state(epoch) == STANDARD_FONT_DOWNLOADING &&
        !rename(resource->temporary,resource->path)) {
        if (epoch == record_store_media_epoch()) (void)unlink(UI_INPUT_DICTIONARY_BACKUP);
        return true;
    }
    if (previous && epoch == record_store_media_epoch())
        (void)rename(UI_INPUT_DICTIONARY_BACKUP,resource->path);
    return false;
}

#ifdef PICO_HOST_SIMULATOR
typedef FILE *resource_stream_t;
#else
typedef esp_http_client_handle_t resource_stream_t;
typedef struct {
    char range[64];
    bool invalid, range_seen, encoded;
} resource_headers_t;

static esp_err_t download_header(esp_http_client_event_t *event) {
    resource_headers_t *headers = event->user_data;
    if (!headers || event->event_id != HTTP_EVENT_ON_HEADER || !event->header_key ||
        !event->header_value) return ESP_OK;
    if (!strcasecmp(event->header_key,"Content-Range")) {
        size_t length = strlen(event->header_value);
        if (headers->range_seen || length >= sizeof(headers->range)) headers->invalid = true;
        else memcpy(headers->range,event->header_value,length+1);
        headers->range_seen = true;
    }
    if (!strcasecmp(event->header_key,"Content-Encoding") && strcasecmp(event->header_value,"identity"))
        headers->encoded = true;
    return ESP_OK;
}
#endif

static void stream_close(resource_stream_t stream) {
    if (!stream) return;
#ifdef PICO_HOST_SIMULATOR
    fclose(stream);
#else
    esp_http_client_cleanup(stream);
#endif
}

static standard_font_state_t stream_open(const resource_t *resource, unsigned offset,
                                         resource_stream_t *stream) {
#ifdef PICO_HOST_SIMULATOR
    const char *fixture = getenv(resource->fixture);
    resource_stream_t input = fixture ? fopen(fixture,"rb") : NULL;
    if (!input || (offset && fseek(input,(long)offset,SEEK_SET))) {
        stream_close(input);
        return STANDARD_FONT_NETWORK_ERROR;
    }
#else
    resource_headers_t headers = {0};
    bool standard_font = resource == &font_resource;
    const esp_http_client_config_t config = {
        .url = resource->url, .crt_bundle_attach = esp_crt_bundle_attach,
        .timeout_ms = 2500, .disable_auto_redirect = true,
        .event_handler = standard_font ? download_header : NULL,
        .user_data = standard_font ? &headers : NULL,
    };
    standard_font_state_t result = STANDARD_FONT_NETWORK_ERROR;
    resource_stream_t input = esp_http_client_init(&config);
    if (!input) return STANDARD_FONT_NETWORK_ERROR;
    bool ready = esp_http_client_set_header(input,"Accept-Encoding","identity") == ESP_OK;
    if (ready && offset) {
        char range[32];
        snprintf(range,sizeof(range),"bytes=%u-",offset);
        ready = esp_http_client_set_header(input,"Range",range) == ESP_OK;
    }
    if (!ready || esp_http_client_open(input,0) != ESP_OK) goto done;
    int64_t length = esp_http_client_fetch_headers(input);
    int status = esp_http_client_get_status_code(input);
    if (length < 0 || (status != 200 && status != 206)) goto done;
    if (headers.invalid || headers.encoded || esp_http_client_is_chunked_response(input) ||
        length != resource->bytes - offset || status != (offset ? 206 : 200)) {
        result = STANDARD_FONT_INVALID;
        goto done;
    }
    if (offset) {
        char expected[sizeof(headers.range)];
        snprintf(expected,sizeof(expected),"bytes %u-%u/%u",offset,resource->bytes-1,resource->bytes);
        if (!headers.range_seen || strcmp(headers.range,expected)) {
            result = STANDARD_FONT_INVALID;
            goto done;
        }
    } else if (headers.range_seen) {
        result = STANDARD_FONT_INVALID;
        goto done;
    }
    if (standard_font && esp_http_client_set_user_data(input,NULL) != ESP_OK) goto done;
    result = STANDARD_FONT_DOWNLOADING;
done:
    if (result != STANDARD_FONT_DOWNLOADING) {
        stream_close(input);
        return result;
    }
#endif
    *stream = input;
    return STANDARD_FONT_DOWNLOADING;
}

static standard_font_state_t stream_connect(const resource_t *resource, unsigned offset,
                                            uint32_t epoch, int64_t deadline, unsigned *retries,
                                            resource_stream_t *stream) {
    for (;;) {
        standard_font_state_t result = transfer_state(epoch);
        if (result != STANDARD_FONT_DOWNLOADING) return result;
        if (esp_timer_get_time() >= deadline) return STANDARD_FONT_NETWORK_ERROR;
        result = stream_open(resource,offset,stream);
        if (result != STANDARD_FONT_NETWORK_ERROR || !*retries) return result;
        --*retries;
    }
}

static standard_font_state_t download(const resource_t *resource) {
    uint32_t epoch = record_store_media_epoch();
    if (!resource_can_install(resource)) return STANDARD_FONT_MEDIA_ERROR;
    uint8_t *buffer = malloc(READ_BYTES), digest[32];
    if (!buffer) return STANDARD_FONT_WRITE_ERROR;
    standard_font_state_t result = STANDARD_FONT_NETWORK_ERROR;
    FILE *out = NULL;
    bool part_created = false;
    bool standard_font = resource == &font_resource;
    unsigned retries = standard_font ? 6 : 0;
    int64_t deadline = esp_timer_get_time() + INT64_C(600000000);
    resource_stream_t input = NULL;
#ifdef PICO_HOST_SIMULATOR
    CC_SHA256_CTX hash;
    bool interrupt_once = standard_font && getenv("PICO_SIM_INTERRUPT_FONT_DOWNLOAD");
    bool interrupt_always = standard_font && getenv("PICO_SIM_REPEAT_FONT_INTERRUPTION");
#else
    psa_hash_operation_t hash = PSA_HASH_OPERATION_INIT;
#endif
    result = stream_connect(resource,0,epoch,deadline,&retries,&input);
    if (result != STANDARD_FONT_DOWNLOADING) goto done;
    if (!standard_font) deadline = esp_timer_get_time() + INT64_C(600000000);
#ifdef PICO_HOST_SIMULATOR
    if (!CC_SHA256_Init(&hash)) { result = STANDARD_FONT_WRITE_ERROR; goto done; }
#else
    if (psa_crypto_init() != PSA_SUCCESS || psa_hash_setup(&hash,PSA_ALG_SHA_256) != PSA_SUCCESS) {
        result = STANDARD_FONT_WRITE_ERROR;
        goto done;
    }
#endif
    result = check_card(epoch,NULL);
    if (result != STANDARD_FONT_DOWNLOADING) goto done;
    int64_t next_card_poll = esp_timer_get_time() + CARD_POLL_INTERVAL_US;
    if (resource->dictionary && mkdir(DICTIONARY_DIR, 0777) && errno != EEXIST) {
        result = STANDARD_FONT_WRITE_ERROR;
        goto done;
    }
    if (resource->input_dictionary &&
        ((mkdir(UI_INPUT_SYSTEM_DIR,0777) && errno != EEXIST) ||
         (mkdir(UI_INPUT_DICTIONARY_DIR,0777) && errno != EEXIST))) {
        result = STANDARD_FONT_WRITE_ERROR;
        goto done;
    }
    // 上一次中断可能留下保留的临时文件。/ An interrupted attempt may leave the reserved temporary file.
    if (unlink(resource->temporary) && errno != ENOENT) { result = STANDARD_FONT_WRITE_ERROR; goto done; }
    out = fopen(resource->temporary,"wb");
    if (!out) { result = STANDARD_FONT_WRITE_ERROR; goto done; }
    part_created = true;

    unsigned total = 0;
    while (total < resource->bytes) {
        result = check_card(epoch,&next_card_poll);
        if (result != STANDARD_FONT_DOWNLOADING) goto done;
        size_t want = resource->bytes - total;
        if (want > READ_BYTES) want = READ_BYTES;
        if (esp_timer_get_time() >= deadline) { result = STANDARD_FONT_NETWORK_ERROR; goto done; }
#ifdef PICO_HOST_SIMULATOR
        int count = (int)fread(buffer,1,want,input);
        if (ferror(input)) count = -1;
        if (total >= resource->bytes / 2 && (interrupt_once || interrupt_always)) {
            count = -1;
            interrupt_once = false;
        }
#else
        int count = esp_http_client_read(input,(char *)buffer,(int)want);
#endif
        if (count <= 0) {
            stream_close(input);
            input = NULL;
            result = STANDARD_FONT_NETWORK_ERROR;
            if (!retries) goto done;
            --retries;
            result = check_card(epoch,NULL);
            if (result != STANDARD_FONT_DOWNLOADING) goto done;
            // 续传接在已写入的前缀之后，沿用同一份摘要。/ Resume after the written prefix and keep the running digest.
            result = stream_connect(resource,total,epoch,deadline,&retries,&input);
            if (result != STANDARD_FONT_DOWNLOADING) goto done;
            continue;
        }
#ifdef PICO_HOST_SIMULATOR
        bool hashed = CC_SHA256_Update(&hash,buffer,(CC_LONG)count);
#else
        bool hashed = psa_hash_update(&hash,buffer,(size_t)count) == PSA_SUCCESS;
#endif
        result = check_card(epoch,&next_card_poll);
        if (result != STANDARD_FONT_DOWNLOADING) goto done;
        if (!hashed || fwrite(buffer,1,(size_t)count,out) != (size_t)count) {
            result = STANDARD_FONT_WRITE_ERROR;
            goto done;
        }
        total += (unsigned)count;
        atomic_store(&s_bytes,total);
#ifdef PICO_HOST_SIMULATOR
        if (getenv("PICO_SIM_CANCEL_FONT_DOWNLOAD")) standard_font_cancel();
#endif
    }
#ifdef PICO_HOST_SIMULATOR
    bool valid = fgetc(input) == EOF && !ferror(input) && CC_SHA256_Final(digest,&hash);
#else
    size_t digest_bytes = 0;
    bool valid = esp_http_client_is_complete_data_received(input) &&
        psa_hash_finish(&hash,digest,sizeof(digest),&digest_bytes) == PSA_SUCCESS &&
        digest_bytes == sizeof(digest);
#endif
    if (!valid || memcmp(digest,resource->digest,sizeof(digest))) { result = STANDARD_FONT_INVALID; goto done; }
    result = check_card(epoch,NULL);
    if (result != STANDARD_FONT_DOWNLOADING) goto done;
    bool synced = !fflush(out) && !fsync(fileno(out));
    if (fclose(out)) synced = false;
    out = NULL;
    result = check_card(epoch,NULL);
    if (result != STANDARD_FONT_DOWNLOADING) goto done;
    if (resource->input_dictionary) {
        char version[UI_INPUT_DICTIONARY_VERSION_BYTES];
        if (!ui_input_dictionary_version(resource->temporary,version) || strcmp(version,resource->version)) {
            result = STANDARD_FONT_INVALID;
            goto done;
        }
    }
    if (!synced || (resource->dictionary && !dictionary_valid(resource->temporary)) || !resource_can_install(resource)) {
        result = STANDARD_FONT_WRITE_ERROR;
        goto done;
    }
    result = transfer_state(epoch);
    if (result != STANDARD_FONT_DOWNLOADING) goto done;
    bool installed = resource->input_dictionary ? replace_input_dictionary(resource,epoch) :
        !rename(resource->temporary,resource->path);
    if (!installed) {
        result = transfer_state(epoch);
        if (result == STANDARD_FONT_DOWNLOADING) result = STANDARD_FONT_WRITE_ERROR;
        goto done;
    }
    part_created = false;
    atomic_fetch_add(&s_storage_revision,1);
    result = STANDARD_FONT_INSTALLED;

done:
    stream_close(input);
#ifndef PICO_HOST_SIMULATOR
    psa_hash_abort(&hash);
#endif
    if (out) fclose(out);
    if (part_created && epoch == record_store_media_epoch() && card_ready() &&
        epoch == record_store_media_epoch()) (void)unlink(resource->temporary);
    free(buffer);
    return result;
}

static void run_download(void) {
    const resource_t *resource = atomic_load(&s_resource);
    standard_font_state_t result;
    if (s_check_input) result = check_input_release();
    else if (resource == &input_resource) {
        resource_t offered = input_resource;
        offered.url = s_input_offer.url;
        offered.bytes = s_input_offer.bytes;
        offered.digest = s_input_offer.digest;
        offered.version = s_input_offer.version;
        result = download(&offered);
    } else result = download(resource);
    if (result != STANDARD_FONT_INSTALLED && atomic_load(&s_cancelled)) result = STANDARD_FONT_CANCELLED;
    atomic_store(&s_state,result);
    atomic_store(&s_running,false);
}

#ifndef PICO_HOST_SIMULATOR
static void worker(void *unused) {
    (void)unused;
    run_download();
    vTaskDelete(NULL);
}
#endif

static void resource_start(const resource_t *resource, bool check_input) {
    if (atomic_load(&s_running)) return;
    if (standard_font_wifi_ready()) app_time_service_network_connected();
    atomic_store(&s_resource,resource);
    atomic_store(&s_bytes,0);
    s_check_input = check_input;
    atomic_store(&s_total,check_input ? 0 : resource == &input_resource ? s_input_offer.bytes : resource->bytes);
    atomic_store(&s_cancelled,false);
    atomic_store(&s_state,check_input ? STANDARD_FONT_CHECKING : STANDARD_FONT_DOWNLOADING);
    atomic_store(&s_running,true);
#ifdef PICO_HOST_SIMULATOR
    run_download();
#else
    if (xTaskCreate(worker,"std_font",8192,NULL,4,NULL) != pdPASS) {
        atomic_store(&s_state,STANDARD_FONT_WRITE_ERROR);
        atomic_store(&s_running,false);
    }
#endif
}

void input_dictionary_check(void) { resource_start(&input_resource,true); }
const char *input_dictionary_online_version(void) { return s_input_offer.version; }
unsigned input_dictionary_online_size(void) { return s_input_offer.bytes; }
void input_dictionary_start(void) {
    if (!atomic_load(&s_running) && s_input_offer.version[0]) resource_start(&input_resource,false);
}
void standard_font_start(void) { resource_start(&font_resource,false); }
unsigned standard_font_size(void) { return font_resource.bytes; }
void dictionary_package_start(dictionary_package_t package) { resource_start(&dictionary_packages[package],false); }

void standard_font_cancel(void) { atomic_store(&s_cancelled,true); }

void standard_font_stop(void) {
    standard_font_cancel();
#ifndef PICO_HOST_SIMULATOR
    while (atomic_load(&s_running)) vTaskDelay(pdMS_TO_TICKS(20));
#endif
}

static standard_font_status_t resource_status(const resource_t *resource) {
    bool busy = atomic_load(&s_running);
    if (atomic_load(&s_resource) != resource) return (standard_font_status_t){.busy = busy};
    unsigned total = atomic_load(&s_total);
    return (standard_font_status_t){atomic_load(&s_state),
        total ? (unsigned)((uint64_t)atomic_load(&s_bytes) * 100u / total) : 0,busy};
}

standard_font_status_t standard_font_status(void) { return resource_status(&font_resource); }
standard_font_status_t dictionary_package_status(dictionary_package_t package) {
    return resource_status(&dictionary_packages[package]);
}

standard_font_status_t input_dictionary_status(void) { return resource_status(&input_resource); }
