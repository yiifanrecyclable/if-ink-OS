/* SPDX-License-Identifier: Apache-2.0
 * 中文：Expat按4KiB分块解析，禁DTD/实体，限制深度、字段、响应数与目录大小。
 * 列出可读内容、PNG/JPEG图片及TTF字体，旧清单和版本目录不显示。
 * List reading files, PNG/JPEG images and TTF fonts; hide legacy manifests/version directories.
 * English: Expat parses 4KiB chunks with DTD/entities disabled and bounded depth, fields, responses and
 * listing size.
 */
#include "cloud_dav.h"
#include "sync_file_policy.h"
#include <ctype.h>
#include <errno.h>
#include <expat.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
typedef struct {
    XML_Parser parser;
    const char *folder;
    cloud_dav_entry_t *out;
    size_t capacity, count, total_items, responses, oldest;
    unsigned depth, response_depth, propstat_depth, capture_depth;
    bool failed, truncated, root, collection, success, folders, prop_collection;
    bool invalid_length, property_length, property_invalid_length;
    char field[32], text[769], href[769];
    size_t text_length;
    cloud_dav_entry_t item, properties;
} dav_parser_t;
static const char *dav_name(const char *name) {
    return !strncmp(name, "DAV:|", 5) ? name + 5 : "";
}
static void stop(dav_parser_t *p) {
    p->failed = true;
    XML_StopParser(p->parser, XML_FALSE);
}
static int hex(char c) {
    return c >= '0' && c <= '9'   ? c - '0'
           : c >= 'a' && c <= 'f' ? c - 'a' + 10
           : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                  : -1;
}
static bool child_href(const char *source, const char *folder, bool collection, char out[241]) {
    const char *origin = "https://dav.jianguoyun.com";
    size_t origin_length = strlen(origin);
    if (!strncmp(source, origin, origin_length) && source[origin_length] == '/')
        source += origin_length;
    if (*source != '/')
        return false;
    char decoded[769];
    size_t n = 0;
    for (const char *p = source; *p; ++p) {
        unsigned c = (unsigned char)*p;
        if (*p == '%') {
            if (!p[1] || !p[2] || hex(p[1]) < 0 || hex(p[2]) < 0)
                return false;
            c = hex(p[1]) * 16 + hex(p[2]);
            p += 2;
        }
        if (!c || c < 32 || c == 127 || n + 1 >= sizeof(decoded))
            return false;
        decoded[n++] = c;
    }
    if (collection && n && decoded[n - 1] == '/')
        --n;
    decoded[n] = 0;
    size_t base = strlen(folder);
    if (strncmp(decoded, folder, base) || !decoded[base])
        return false;
    const char *child = decoded + base;
    if (strchr(child, '/'))
        return false;
    if (cloud_relative_path(child))
        strcpy(out, child);
    return true;
}
static void XMLCALL start(void *data, const char *name, const char **attrs) {
    (void)attrs;
    dav_parser_t *p = data;
    const char *tag = dav_name(name);
    if (++p->depth > 16) {
        stop(p);
        return;
    }
    if (p->depth == 1) {
        p->root = !strcmp(tag, "multistatus");
        if (!p->root)
            stop(p);
    }
    if (!strcmp(tag, "response")) {
        if (p->response_depth) {
            stop(p);
            return;
        }
        if (++p->responses > CLOUD_DAV_ENTRY_MAX) {
            stop(p);
            return;
        }
        p->response_depth = p->depth;
        memset(&p->item, 0, sizeof(p->item));
        p->href[0] = 0;
        p->collection = false;
        p->invalid_length = false;
    }
    if (!p->response_depth)
        return;
    if (!strcmp(tag, "propstat")) {
        p->propstat_depth = p->depth;
        memset(&p->properties, 0, sizeof(p->properties));
        p->success = false;
        p->property_length = false;
        p->property_invalid_length = false;
        p->prop_collection = false;
    }
    if (!strcmp(tag, "collection")) {
        if (p->propstat_depth)
            p->prop_collection = true;
        else
            p->collection = true;
    }
    if (!strcmp(tag, "href") || !strcmp(tag, "getetag") || !strcmp(tag, "creationdate") ||
        !strcmp(tag, "getlastmodified") || !strcmp(tag, "getcontentlength") || !strcmp(tag, "status")) {
        if (p->capture_depth) {
            stop(p);
            return;
        }
        snprintf(p->field, sizeof(p->field), "%s", tag);
        p->capture_depth = p->depth;
        p->text_length = 0;
        p->text[0] = 0;
    }
}
static void XMLCALL text(void *data, const char *value, int length) {
    dav_parser_t *p = data;
    if (!p->capture_depth)
        return;
    if (length < 0 || p->text_length + (size_t)length >= sizeof(p->text)) {
        stop(p);
        return;
    }
    memcpy(p->text + p->text_length, value, length);
    p->text_length += length;
    p->text[p->text_length] = 0;
}
static uint64_t modified_date(const char *value) {
    char day[4], month[4], zone[4], iso[25];
    unsigned d, y, h, m, s;
    static const char *const months[] = {"Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec"};
    if (sscanf(value, "%3s, %2u %3s %4u %2u:%2u:%2u %3s", day, &d, month, &y, &h, &m, &s, zone) != 8 ||
        strcmp(zone, "GMT") || !y || y > 9999 || !d || d > 31 || h > 23 || m > 59 || s > 59)
        return 0;
    for (unsigned i = 0; i < sizeof(months) / sizeof(*months); ++i) {
        if (!strcmp(month, months[i])) {
            snprintf(iso, sizeof(iso), "%04u-%02u-%02uT%02u:%02u:%02uZ", y, i + 1, d, h, m, s);
            uint64_t stamp;
            return cloud_timestamp(iso, &stamp) ? stamp : 0;
        }
    }
    return 0;
}

static int newest_first(const void *a, const void *b) {
    const cloud_dav_entry_t *x = a, *y = b;
    if (x->date_ms != y->date_ms)
        return x->date_ms > y->date_ms ? -1 : 1;
    return strcmp(x->href, y->href);
}

static void remember_entry(dav_parser_t *p) {
    if (p->count < p->capacity) {
        const size_t index = p->count++;
        p->out[index] = p->item;
        if (!index || newest_first(&p->out[index], &p->out[p->oldest]) > 0)
            p->oldest = index;
    } else if (p->folders) {
        p->truncated = true;
    } else if (newest_first(&p->item, &p->out[p->oldest]) < 0) {
        p->out[p->oldest] = p->item;
        p->oldest = 0;
        for (size_t i = 1; i < p->count; ++i)
            if (newest_first(&p->out[i], &p->out[p->oldest]) > 0)
                p->oldest = i;
    }
}

static void XMLCALL end(void *data, const char *name) {
    dav_parser_t *p = data;
    const char *tag = dav_name(name);
    if (p->capture_depth == p->depth) {
        const char *v = p->text;
        while (isspace((unsigned char)*v))
            ++v;
        size_t n = strlen(v);
        while (n && isspace((unsigned char)v[n - 1]))
            --n;
        char value[769];
        memcpy(value, v, n);
        value[n] = 0;
        cloud_dav_entry_t *item = p->propstat_depth ? &p->properties : &p->item;
        if (!strcmp(tag, "href"))
            snprintf(p->href, sizeof(p->href), "%s", value);
        else if (!strcmp(tag, "status")) {
            p->success = strstr(value, " 200 ") != NULL;
        } else if (!strcmp(tag, "getetag")) {
            if (n >= sizeof(item->etag))
                stop(p);
            else
                strcpy(item->etag, value);
        } else if (!strcmp(tag, "getlastmodified")) {
            if (n >= sizeof(item->modified))
                stop(p);
            else
                strcpy(item->modified, value);
        } else if (!strcmp(tag, "creationdate")) {
            if (n < sizeof(item->created_at) && cloud_timestamp(value, &item->created_ms))
                strcpy(item->created_at, value);
        } else if (!strcmp(tag, "getcontentlength")) {
            char *last;
            errno = 0;
            unsigned long long bytes = strtoull(value, &last, 10);
            bool valid = *value >= '0' && *value <= '9' && !*last && errno != ERANGE;
            if (p->propstat_depth) {
                p->property_length = valid;
                p->property_invalid_length |= !valid;
            } else {
                p->invalid_length |= !valid;
            }
            if (valid)
                item->bytes = bytes;
        }
        p->capture_depth = 0;
    }
    if (!strcmp(tag, "propstat") && p->propstat_depth == p->depth) {
        if (p->success) {
            p->collection |= p->prop_collection;
            if (p->properties.etag[0])
                strcpy(p->item.etag, p->properties.etag);
            if (p->properties.modified[0])
                strcpy(p->item.modified, p->properties.modified);
            if (p->properties.created_at[0]) {
                strcpy(p->item.created_at, p->properties.created_at);
                p->item.created_ms = p->properties.created_ms;
            }
            p->invalid_length |= p->property_invalid_length;
            if (p->property_length)
                p->item.bytes = p->properties.bytes;
        }
        p->propstat_depth = 0;
    }
    if (!strcmp(tag, "response") && p->response_depth == p->depth) {
        bool direct_child = child_href(p->href, p->folder, p->collection, p->item.href);
        if (direct_child)
            ++p->total_items;
        if (direct_child && p->item.href[0] && p->collection == p->folders) {
            bool supported = p->folders || (sync_file_kind(p->item.href) != SYNC_FILE_UNSUPPORTED &&
                                            document_store_safe_filename(p->item.href));
            if (supported && !p->folders && p->invalid_length) {
                stop(p);
            } else if (supported) {
                if (!p->folders) {
                    p->item.date_ms = modified_date(p->item.modified);
                    p->item.date_fallback = !p->item.date_ms;
                    if (!p->item.date_ms)
                        p->item.date_ms = p->item.created_ms;
                }
                remember_entry(p);
            }
        }
        p->response_depth = 0;
    }
    if (p->depth)
        --p->depth;
}
static void XMLCALL doctype(void *data, const char *name, const char *system, const char *public_id,
                            int subset) {
    (void)name;
    (void)system;
    (void)public_id;
    (void)subset;
    stop(data);
}
esp_err_t cloud_dav_parse(FILE *file, const char *folder, cloud_dav_entry_t *out, size_t capacity,
                          bool folders, cloud_dav_listing_t *listing) {
    if (!file || !folder || *folder != '/' || folder[strlen(folder) - 1] != '/' || !out || !capacity ||
        capacity > CLOUD_DAV_ENTRY_MAX || !listing)
        return ESP_ERR_INVALID_ARG;
    *listing = (cloud_dav_listing_t){0};
    dav_parser_t *p = calloc(1, sizeof(*p));
    if (!p)
        return ESP_ERR_NO_MEM;
    p->folder = folder;
    p->out = out;
    p->capacity = capacity;
    p->folders = folders;
    p->parser = XML_ParserCreateNS("UTF-8", '|');
    if (!p->parser) {
        free(p);
        return ESP_ERR_NO_MEM;
    }
    XML_SetUserData(p->parser, p);
    XML_SetElementHandler(p->parser, start, end);
    XML_SetCharacterDataHandler(p->parser, text);
    XML_SetStartDoctypeDeclHandler(p->parser, doctype);
    XML_SetParamEntityParsing(p->parser, XML_PARAM_ENTITY_PARSING_NEVER);
    char buffer[4096];
    size_t total = 0, n;
    esp_err_t result = ESP_OK;
    while ((n = fread(buffer, 1, sizeof(buffer), file))) {
        total += n;
        if (total > CLOUD_XML_MAX) {
            result = ESP_ERR_INVALID_SIZE;
            break;
        }
        if (XML_Parse(p->parser, buffer, n, 0) == XML_STATUS_ERROR) {
            result = p->responses > CLOUD_DAV_ENTRY_MAX ? ESP_ERR_INVALID_SIZE : ESP_ERR_INVALID_RESPONSE;
            break;
        }
    }
    if (result == ESP_OK && (ferror(file) || p->failed ||
                             XML_Parse(p->parser, "", 0, 1) == XML_STATUS_ERROR || !p->root))
        result = ESP_ERR_INVALID_RESPONSE;
    if (result == ESP_OK) {
        qsort(out, p->count, sizeof(*out), newest_first);
        // 达到服务端单次请求上限时无法确认目录已经读全。/ A response at the server limit may omit entries.
        *listing = (cloud_dav_listing_t){p->count, p->total_items,
                                         p->truncated || p->responses >= CLOUD_DAV_ENTRY_MAX};
    }
    XML_ParserFree(p->parser);
    free(p);
    return result;
}
