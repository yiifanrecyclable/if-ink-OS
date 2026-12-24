/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 *
 * 中文：有界 EPUB 元数据解析；ZIP 和正文解析由独立后端负责。
 * English: Bounded EPUB metadata parsing; separate backends own ZIP and body conversion.
 *
 * 冻结：只读；不解析外部实体；最多 8192 个清单项与章节；累计原始 HTML 字节用于进度。
 * Frozen: Read-only; no external entity resolution; at most 8192 manifest items and chapters; progress uses source HTML bytes.
 * 为兼容图片较多的大 EPUB 扩大清单容量，章节仍保持有界。
 * The manifest capacity grows for image-rich EPUBs while chapter allocation remains bounded.
 * 目录兼容 EPUB 3 的 type/role 标记和无标记单导航；正文编号题头优先并写入索引。
 * Navigation accepts EPUB 3 type/role markers and an unmarked nav; numbered body headings take priority and are cached.
 */
#include "book_epub.h"
#include "book_index_cache.h"
#include "book_image_header.h"
#include "book_store.h"
#include "zip_reader.h"
#include "esp_heap_caps.h"
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <stdio.h>
#include <ctype.h>
#include <pthread.h>
#include "zlib.h"

#define EPUB_MANIFEST_MAX 8192
#define EPUB_CHAPTER_MAX 8192
#define EPUB_AUXILIARY_BASE EPUB_CHAPTER_MAX
#define EPUB_NAV_MAX 8192
#define EPUB_XML_DEPTH 64
#define EPUB_PATH_CAP 512
#define EPUB_ID_CAP 128
#define EPUB_TITLE_CAP 160
#define EPUB_ENTRY_MAX (4u * 1024u * 1024u)
#define EPUB_COVER_PAGE_MAX (64u * 1024u)
#define EPUB_CACHE_VERSION 107u
#define EPUB_META_CACHE_VERSION 3u
#define EPUB_META_CACHE_TAG "epmeta"
#define EPUB_CSS_MAX (256u * 1024u)
#define EPUB_CSS_FILE_MAX (128u * 1024u)

// 不搬移的块链表保存按实际长度分配的标题/锚点。/ Stable blocks pool variable-length titles and anchors.
typedef struct text_block {
    struct text_block *next;
    size_t used,cap;
    char data[];
} text_block_t;
typedef struct {
    int zip_index; ///< ZIP 条目 / ZIP entry
    uint32_t offset; ///< spine 累计原始字节 / Cumulative source bytes in spine
    const char *title; ///< 池内标题 / Pooled title
    bool titled; ///< 已从目录命名 / Named from navigation
    bool nav_titled; ///< 正式 NCX/NAV 指向本章 / Linked by the authored navigation
    bool heading_checked; ///< 缺目录标题时已检查正文 / Body checked for a missing navigation label
    bool toc_visible; ///< 目录选择结果，打开目录时计算 / Visibility calculated when opening the TOC
} chapter_t;
typedef struct {
    uint16_t chapter;
    bool valid, visible;
    uint16_t parent; ///< One-based index of the authored parent, or zero.
    uint16_t subtoc_first; ///< 0 未验证，UINT16_MAX 无子项 / 0 unchecked, UINT16_MAX no children
    uint32_t source_offset; ///< XHTML 起始标签偏移；没有时为 UINT32_MAX / Source tag offset or UINT32_MAX
    const char* title;
    const char* anchor;
} nav_entry_t;
typedef struct {
    uint16_t parent, position, row, number, children;
    uint8_t depth;
    bool expanded, shown;
} outline_entry_t;
struct book_epub {
    zip_reader_t *zip; ///< ZIP 所有权 / ZIP ownership
    chapter_t *chapters; ///< 按实际章节数分配的 PSRAM 表 / PSRAM table sized to actual spine
    size_t count; ///< 章节数 / Chapter count
    size_t chapter_capacity;
    uint8_t *manifest_html; ///< Local XHTML entries, loaded only when following a link outside the spine.
    uint32_t total; ///< 原始 HTML 字节总量 / Total source HTML bytes
    char source_path[EPUB_PATH_CAP]; ///< 延迟目录缓存来源 / Source for lazy navigation cache
    bool headings_dirty; ///< 标题需要写回 / Titles need caching
    bool navigation_ready; ///< 本次打开已筛选目录 / Navigation prepared for this open
    size_t navigation_count; ///< 可见目录条数 / Visible navigation entries
    nav_entry_t *navigation; ///< 独立于 spine 的 NCX/NAV 目录 / Authored TOC, independent of spine
    uint16_t *visible_index; ///< 可见目录位置直接映射 / Direct index for visible navigation
    outline_entry_t *outline;
    uint16_t *outline_index;
    size_t outline_count;
    size_t authored_count;
    size_t navigation_capacity;
    bool body_scanned; ///< 正文编号标题已检查并缓存 / Numbered body headings already indexed
    book_subheading_t *subtoc_items;
    char *subtoc_prefix;
    size_t subtoc_parent, subtoc_next, subtoc_end, subtoc_count;
    size_t subtoc_probe_parent, subtoc_probe_next;
    bool subtoc_open, subtoc_complete;
    bool english_hint, vietnamese_hint;
    content_language_t language;
    bool language_dirty;
    text_block_t *text_blocks,*text_last;
};
typedef struct {
    uint32_t count;
    uint32_t total;
    uint32_t authored_count;
    uint8_t body_scanned, english_hint, vietnamese_hint, reserved;
} epub_cache_payload_t;
typedef struct {
    char title[256];
    char author[160];
    uint32_t checksum;
} epub_meta_cache_payload_t;
typedef struct {
    char id[EPUB_ID_CAP]; ///< manifest 标识 / Manifest identifier
    int zip_index; ///< 借用 ZIP 条目名称，不为每个项目保存 512 字节路径 / Borrow ZIP name
    bool nav, ncx, html; ///< 媒体用途 / Media roles
} item_t;
typedef struct { const char *p; size_t n; } span_t;
typedef enum { XML_OPEN, XML_CLOSE, XML_TEXT } xml_kind_t;
typedef struct {
    xml_kind_t kind; ///< token 类型 / Token kind
    span_t name, attrs, text; ///< 输入借用片段 / Borrowed input spans
    size_t depth; ///< 当前元素深度 / Current element depth
    bool empty, cdata; ///< 自闭合及原文段 / Self-closing and literal text
} token_t;
typedef struct {
    const char *p, *end; ///< 输入范围 / Input bounds
    span_t stack[EPUB_XML_DEPTH]; ///< 嵌套名称 / Nested names
    size_t depth; ///< 当前嵌套 / Current nesting
    size_t roots; ///< 根节点数 / Root element count
    bool failed; ///< 解析错误 / Parse error
} xml_t;
static void *psram(size_t n);

/* ---- 标题与锚点池 / Title and anchor pool ---- */

#define TEXT_BLOCK_MIN 4096u

static const char* text_blocks_intern(text_block_t** head, text_block_t** last,
                                      const char* text, size_t len) {
    if (text == NULL) return NULL;
    text_block_t* blk = *last;
    if (blk == NULL || blk->cap - blk->used < len + 1) {
        size_t cap = len + 1 > TEXT_BLOCK_MIN ? len + 1 : TEXT_BLOCK_MIN;
        text_block_t* next = psram(sizeof(*next) + cap);
        if (next == NULL) return NULL;
        next->next = NULL;
        next->used = 0;
        next->cap = cap;
        if (blk != NULL) blk->next = next;
        else *head = next;
        *last = next;
        blk = next;
    }
    char* at = blk->data + blk->used;
    memcpy(at, text, len);
    at[len] = 0;
    blk->used += len + 1;
    return at;
}

static void text_blocks_free(text_block_t** head, text_block_t** last) {
    text_block_t* blk = *head;
    while (blk != NULL) {
        text_block_t* next = blk->next;
        free(blk);
        blk = next;
    }
    *head = NULL;
    *last = NULL;
}

static const char* text_intern(book_epub_t* book, const char* text, size_t len) {
    const char* at = text_blocks_intern(&book->text_blocks, &book->text_last, text, len);
    // 池分配失败时退回一个静态空串：标题在几十处被 strlen/strcmp 直接读，不能是空指针。
    // Falls back to a static empty string if the pool cannot grow: titles are read with
    // strlen/strcmp in dozens of places and must never be null.
    return at != NULL ? at : "";
}

// 定长字段变成指针之后，原先靠 sizeof 兜住的长度要显式截断。
// With fixed fields turned into pointers, the length those sizeof expressions used to bound has
// to be applied explicitly.
static const char* text_intern_cap(book_epub_t* book, const char* text, size_t cap) {
    size_t len = strlen(text);
    if (len > cap - 1) len = cap - 1;
    return text_intern(book, text, len);
}

static void text_pool_free(book_epub_t* book) {
    text_blocks_free(&book->text_blocks, &book->text_last);
}

// 池里的字符串按 uint16 长度加字节写盘；上限就是它替下来的那个定长缓冲。
// A pooled string is written as a uint16 length plus its bytes; the cap is the fixed buffer it
// replaced.
static bool cache_write_text(FILE* cache, const char* text) {
    size_t len = text != NULL ? strlen(text) : 0;
    if (len > EPUB_TITLE_CAP) len = EPUB_TITLE_CAP;
    uint16_t n = (uint16_t)len;
    return fwrite(&n, sizeof(n), 1, cache) == 1 &&
           (len == 0 || fwrite(text, 1, len, cache) == len);
}

static bool cache_read_text(book_epub_t* book, FILE* cache, const char** out) {
    uint16_t n = 0;
    if (fread(&n, sizeof(n), 1, cache) != 1 || n > EPUB_TITLE_CAP) return false;
    char buf[EPUB_TITLE_CAP+1];
    if (n != 0 && fread(buf, 1, n, cache) != n) return false;
    buf[n] = 0;
    *out = text_blocks_intern(&book->text_blocks,&book->text_last,buf,n);
    return *out != NULL;
}

// 磁盘只存固定宽度元数据，不存指针、bool对象表示或宿主结构体布局。/ Persist fixed-width metadata, never pointers, bool representations or host struct layouts.
typedef struct {int32_t zip_index;uint32_t offset;uint8_t flags,reserved[3];} cache_chapter_t;
typedef struct {uint32_t source_offset;uint16_t chapter,parent;uint8_t flags,reserved[3];} cache_nav_t;
static bool epub_cache_load(const char* source, book_epub_t* book) {
    char path[112]; book_index_cache_header_t key;
    if (!book_index_cache_prepare(source, "epub", EPUB_CACHE_VERSION, path, sizeof(path), &key)) return false;
    FILE* cache = book_index_cache_open_read(path, &key);
    if (!cache) return false;
    epub_cache_payload_t payload;
    bool ok = fread(&payload, 1, sizeof(payload), cache) == sizeof(payload) &&
        payload.count > 0 && payload.count <= EPUB_CHAPTER_MAX &&
        payload.authored_count <= EPUB_NAV_MAX && payload.body_scanned <= 1 &&
        payload.english_hint <= 1 && payload.vietnamese_hint <= 1;
    // 结构体里的标题现在是指针，不能整块落盘：先读元数据，再按同样的顺序把字符串接回池里。
    // The entry's title is a pointer now and cannot be dumped as a block: read the metadata, then
    // rebind each string into the pool in the same order.
    if (ok) {
        book->chapters = psram(payload.count * sizeof(*book->chapters));
        ok = book->chapters != NULL;
        if (ok) book->chapter_capacity = payload.count;
    }
    for (size_t i = 0; ok && i < payload.count; ++i) {
        cache_chapter_t entry;
        ok=fread(&entry,sizeof(entry),1,cache)==1;
        if(!ok)break;
        if(entry.flags>15){ok=false;break;}
        book->chapters[i]=(chapter_t){.zip_index=entry.zip_index,.offset=entry.offset,
            .titled=(entry.flags&1)!=0,.nav_titled=(entry.flags&2)!=0,
            .heading_checked=(entry.flags&4)!=0,.toc_visible=(entry.flags&8)!=0};
        ok = cache_read_text(book, cache, &book->chapters[i].title);
    }
    if (ok && payload.authored_count) {
        book->navigation = psram(payload.authored_count * sizeof(*book->navigation));
        ok = book->navigation != NULL;
    }
    for (size_t i = 0; ok && i < payload.authored_count; ++i) {
        cache_nav_t entry;
        ok=fread(&entry,sizeof(entry),1,cache)==1;
        if(!ok)break;
        if(entry.flags>3 || entry.parent > i){ok=false;break;}
        book->navigation[i]=(nav_entry_t){.chapter=entry.chapter,.source_offset=entry.source_offset,
            .parent=entry.parent,.valid=(entry.flags&1)!=0,.visible=(entry.flags&2)!=0};
        ok = cache_read_text(book, cache, &book->navigation[i].title) &&
             cache_read_text(book, cache, &book->navigation[i].anchor);
    }
    if (ok) ok = fgetc(cache) == EOF;
    fclose(cache);
    uint32_t previous = 0;
    for (size_t i = 0; ok && i < payload.count; ++i) {
        chapter_t* chapter = &book->chapters[i];
        ok = chapter->zip_index >= 0 && zip_entry_name(book->zip, chapter->zip_index) &&
            chapter->offset >= previous && chapter->offset <= payload.total &&
            chapter->title != NULL;
        previous = chapter->offset;
    }
    for (size_t i = 0; ok && i < payload.authored_count; ++i) {
        nav_entry_t *entry = &book->navigation[i];
        ok = entry->chapter < payload.count &&
             (entry->source_offset == UINT32_MAX ||
              entry->source_offset < zip_entry_size(book->zip, book->chapters[entry->chapter].zip_index)) &&
             entry->title != NULL && entry->anchor != NULL;
    }
    if (!ok) {
        // 损坏或写入中断的索引必须释放两张表；随后才重建正文目录。
        // Release both partially loaded tables before rebuilding a damaged index.
        free(book->navigation); book->navigation = NULL; book->navigation_capacity = 0;
        free(book->chapters); book->chapters = NULL; book->chapter_capacity = 0;
        text_pool_free(book);
        return false;
    }
    book->count = payload.count; book->total = payload.total; book->authored_count = payload.authored_count;
    book->navigation_capacity = payload.authored_count;
    book->body_scanned = payload.body_scanned != 0;
    book->english_hint = payload.english_hint != 0;
    book->vietnamese_hint = payload.vietnamese_hint != 0;
    return true;
}

static void epub_cache_save(const char* source, const book_epub_t* book) {
    char path[112], temp[120]; book_index_cache_header_t key;
    if (!book_index_cache_prepare(source, "epub", EPUB_CACHE_VERSION, path, sizeof(path), &key)) return;
    FILE* cache = book_index_cache_open_write(path, &key, temp, sizeof(temp));
    if (!cache) return;
    epub_cache_payload_t payload = {.count = (uint32_t)book->count, .total = book->total,
                                    .authored_count = (uint32_t)book->authored_count,
                                    .body_scanned = book->body_scanned ? 1 : 0,
                                    .english_hint = book->english_hint,
                                    .vietnamese_hint = book->vietnamese_hint};
    bool ok = fwrite(&payload, 1, sizeof(payload), cache) == sizeof(payload);
    for (size_t i = 0; ok && i < book->count; ++i) {
        const chapter_t *c=&book->chapters[i];
        cache_chapter_t entry={.zip_index=c->zip_index,.offset=c->offset,
            .flags=(c->titled?1:0)|(c->nav_titled?2:0)|(c->heading_checked?4:0)|(c->toc_visible?8:0)};
        ok = fwrite(&entry, sizeof(entry), 1, cache) == 1 &&
             cache_write_text(cache, book->chapters[i].title);
    }
    for (size_t i = 0; ok && i < book->authored_count; ++i) {
        const nav_entry_t *n=&book->navigation[i];
        cache_nav_t entry={.chapter=n->chapter,.source_offset=n->source_offset,.parent=n->parent,
            .flags=(n->valid?1:0)|(n->visible?2:0)};
        ok = fwrite(&entry, sizeof(entry), 1, cache) == 1 &&
             cache_write_text(cache, book->navigation[i].title) &&
             cache_write_text(cache, book->navigation[i].anchor);
    }
    (void)book_index_cache_finish_write(cache, temp, path, ok);
}

/* ---- XML 边界与实体 / XML bounds and entities ---- */

static void *psram(size_t n) { return heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); }
static bool nav_reserve(book_epub_t *book, size_t needed) {
    if (needed <= book->navigation_capacity) return true;
    size_t cap = book->navigation_capacity ? book->navigation_capacity * 2 : 16;
    if (cap < needed) cap = needed;
    if (cap > EPUB_NAV_MAX) cap = EPUB_NAV_MAX;
    nav_entry_t *items = heap_caps_realloc(book->navigation, cap * sizeof(*items),
                                             MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!items) return false;
    book->navigation = items; book->navigation_capacity = cap;
    return true;
}
static bool equal(span_t s, const char *text) { return s.n == strlen(text) && !memcmp(s.p, text, s.n); }
static bool local_name(span_t s, const char *name) {
    for (size_t i = 0; i < s.n; ++i) if (s.p[i] == ':') { s.n -= i + 1; s.p += i + 1; break; }
    return equal(s, name);
}
static bool begins(const char *p, const char *end, const char *s) {
    size_t n = strlen(s); return (size_t)(end - p) >= n && !memcmp(p, s, n);
}
static const char *find_end(const char *p, const char *end, const char *marker) {
    size_t n = strlen(marker);
    while ((size_t)(end - p) >= n) { if (!memcmp(p, marker, n)) return p; ++p; }
    return NULL;
}
static bool space(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }
static bool name_char(char c) { return !space(c) && c != '/' && c != '>' && c != '=' && c != '<' && c != '\'' && c != '"'; }
static size_t utf8_encode(uint32_t cp, char out[4]) {
    if (cp < 0x80) { out[0] = (char)cp; return 1; }
    if (cp < 0x800) { out[0] = 0xc0 | (cp >> 6); out[1] = 0x80 | (cp & 63); return 2; }
    if (cp < 0x10000) { out[0] = 0xe0 | (cp >> 12); out[1] = 0x80 | ((cp >> 6) & 63); out[2] = 0x80 | (cp & 63); return 3; }
    out[0] = 0xf0 | (cp >> 18); out[1] = 0x80 | ((cp >> 12) & 63); out[2] = 0x80 | ((cp >> 6) & 63); out[3] = 0x80 | (cp & 63); return 4;
}
static size_t utf8_read(const char *p, size_t n, uint32_t *cp) {
    unsigned char a = (unsigned char)p[0];
    if (a < 0x80) { *cp = a; return 1; }
    size_t count = a >= 0xc2 && a <= 0xdf ? 2 : a >= 0xe0 && a <= 0xef ? 3 : a >= 0xf0 && a <= 0xf4 ? 4 : 0;
    if (!count || count > n) return 0;
    uint32_t value = a & (0x7f >> count);
    for (size_t i = 1; i < count; ++i) {
        unsigned char b = (unsigned char)p[i]; if ((b & 0xc0) != 0x80) return 0;
        value = (value << 6) | (b & 63);
    }
    if ((count == 2 && value < 0x80) || (count == 3 && value < 0x800) || (count == 4 && value < 0x10000) || value > 0x10ffff || (value >= 0xd800 && value <= 0xdfff)) return 0;
    *cp = value; return count;
}
static int hex(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}
static bool entity(span_t s, uint32_t *cp) {
    if (equal(s, "amp")) *cp = '&';
    else if (equal(s, "lt")) *cp = '<';
    else if (equal(s, "gt")) *cp = '>';
    else if (equal(s, "quot")) *cp = '"';
    else if (equal(s, "apos")) *cp = '\'';
    else if (equal(s, "nbsp")) *cp = 160;
    else if (s.n > 1 && s.p[0] == '#') {
        size_t i = 1; unsigned base = 10;
        if (s.p[i] == 'x' || s.p[i] == 'X') { base = 16; ++i; }
        if (i == s.n) return false;
        uint32_t value = 0;
        for (; i < s.n; ++i) {
            int digit = hex(s.p[i]); if (digit < 0 || (unsigned)digit >= base || value > (0x10ffffu - (unsigned)digit) / base) return false;
            value = value * base + (unsigned)digit;
        }
        if (!value || value > 0x10ffff || (value >= 0xd800 && value <= 0xdfff)) return false;
        *cp = value;
    } else return false;
    return true;
}
// 属性必须完整容纳；目录标题可在标量边界截断。/ Attributes must fit fully; navigation labels may truncate at scalar boundaries.
static bool decode(span_t s, char *out, size_t cap, bool label, bool literal) {
    size_t used = strlen(out); bool full = false;
    for (size_t i = 0; i < s.n;) {
        uint32_t cp; size_t n;
        if (!literal && s.p[i] == '&') {
            size_t end = i + 1; while (end < s.n && s.p[end] != ';' && end - i < 20) ++end;
            if (end == s.n || s.p[end] != ';' || !entity((span_t){s.p + i + 1, end - i - 1}, &cp)) return false;
            n = end - i + 1;
        } else { n = utf8_read(s.p + i, s.n - i, &cp); if (!n) return false; }
        i += n;
        if (!cp || (cp < 32 && cp != '\n' && cp != '\r' && cp != '\t')) return false;
        if (label && (cp == 160 || cp == ' ' || cp == '\t' || cp == '\n' || cp == '\r')) {
            if (!used || out[used - 1] == ' ') continue;
            cp = ' ';
        }
        char bytes[4]; size_t bytes_n = utf8_encode(cp, bytes);
        if (full || used + bytes_n >= cap) { if (!label) return false; full = true; continue; }
        memcpy(out + used, bytes, bytes_n); used += bytes_n; out[used] = 0;
    }
    return true;
}
static bool attr_next(span_t attrs, size_t *offset, span_t *name, span_t *value) {
    size_t i = *offset; while (i < attrs.n && space(attrs.p[i])) ++i;
    if (i == attrs.n) { *offset = i; return false; }
    size_t start = i; while (i < attrs.n && name_char(attrs.p[i])) ++i;
    if (i == start) { *offset = SIZE_MAX; return false; }
    *name = (span_t){attrs.p + start, i - start};
    while (i < attrs.n && space(attrs.p[i])) ++i;
    if (i == attrs.n || attrs.p[i++] != '=') { *offset = SIZE_MAX; return false; }
    while (i < attrs.n && space(attrs.p[i])) ++i;
    if (i == attrs.n || (attrs.p[i] != '\'' && attrs.p[i] != '"')) { *offset = SIZE_MAX; return false; }
    char quote = attrs.p[i++]; start = i;
    while (i < attrs.n && attrs.p[i] != quote) { if (attrs.p[i] == '<') { *offset = SIZE_MAX; return false; } ++i; }
    if (i == attrs.n) { *offset = SIZE_MAX; return false; }
    *value = (span_t){attrs.p + start, i - start}; *offset = i + 1; return true;
}
static bool attribute(token_t t, const char *wanted, char *out, size_t cap) {
    size_t offset = 0; span_t name, value; bool found = false; out[0] = 0;
    while (attr_next(t.attrs, &offset, &name, &value)) if (equal(name, wanted)) {
        if (found || !decode(value, out, cap, false, false)) return false;
        found = true;
    }
    return offset != SIZE_MAX;
}
static bool xml_next(xml_t *xml, token_t *t) {
    memset(t, 0, sizeof(*t));
    while (xml->p < xml->end && !xml->failed) {
        const char *p = xml->p;
        if (*p != '<') {
            const char *start = p; while (p < xml->end && *p != '<') ++p;
            if (!xml->depth) {
                const char *q = start; while (q < p && space(*q)) ++q;
                if (q != p) break;
            }
            t->kind = XML_TEXT; t->text = (span_t){start, (size_t)(p - start)}; t->depth = xml->depth; xml->p = p; return true;
        }
        if (begins(p, xml->end, "<!--") || begins(p, xml->end, "<?")) {
            bool comment = p[1] == '!'; const char *marker = comment ? "-->" : "?>";
            const char *end = find_end(p + (comment ? 4 : 2), xml->end, marker);
            if (!end) break;
            xml->p = end + strlen(marker); continue;
        }
        if (begins(p, xml->end, "<![CDATA[")) {
            if (!xml->depth) break;
            const char *end = find_end(p + 9, xml->end, "]]>"); if (!end) break;
            t->kind = XML_TEXT; t->cdata = true; t->text = (span_t){p + 9, (size_t)(end - p - 9)}; t->depth = xml->depth; xml->p = end + 3; return true;
        }
        if (begins(p, xml->end, "<!DOCTYPE")) {
            // 跳过声明但从不读取外部 DTD；内部实体也不展开。/ Skip declarations without loading external DTDs or expanding internal entities.
            int brackets = 0; char quote = 0; p += 9;
            while (p < xml->end) {
                char c = *p++;
                if (quote) { if (c == quote) quote = 0; continue; }
                if (c == '\'' || c == '"') quote = c;
                else if (c == '[') ++brackets;
                else if (c == ']') { if (!brackets) break; --brackets; }
                else if (c == '>' && !brackets) { xml->p = p; break; }
            }
            if (xml->p != p || quote || brackets) break;
            continue;
        }
        ++p; bool closing = p < xml->end && *p == '/'; if (closing) ++p;
        const char *name = p; while (p < xml->end && name_char(*p)) ++p;
        if (p == name) break;
        t->name = (span_t){name, (size_t)(p - name)};
        const char *attrs = p; char quote = 0;
        while (p < xml->end) {
            if (quote) { if (*p == quote) quote = 0; }
            else if (*p == '\'' || *p == '"') quote = *p;
            else if (*p == '>') break;
            ++p;
        }
        if (p == xml->end || quote) break;
        const char *end = p; while (end > attrs && space(end[-1])) --end;
        if (end > attrs && end[-1] == '/') { t->empty = true; --end; }
        t->attrs = (span_t){attrs, (size_t)(end - attrs)};
        size_t at = 0; span_t an, av; while (attr_next(t->attrs, &at, &an, &av)) {}
        if (at == SIZE_MAX) break;
        if (closing) {
            if (t->empty || !xml->depth || t->attrs.n) {
                bool only_space = !t->empty && xml->depth;
                for (size_t i = 0; i < t->attrs.n; ++i) if (!space(t->attrs.p[i])) only_space = false;
                if (!only_space) break;
            }
            span_t top = xml->stack[xml->depth - 1];
            if (top.n != t->name.n || memcmp(top.p, t->name.p, top.n)) break;
            t->kind = XML_CLOSE; t->depth = xml->depth; --xml->depth;
        } else {
            if (xml->depth == EPUB_XML_DEPTH) break;
            if (!xml->depth && ++xml->roots != 1) break;
            t->kind = XML_OPEN; t->depth = xml->depth + 1;
            if (!t->empty) xml->stack[xml->depth++] = t->name;
        }
        xml->p = p + 1; return true;
    }
    if (xml->p != xml->end || xml->depth || xml->roots != 1) xml->failed = true;
    return false;
}
static void xml_reader(xml_t *xml, const char *text, size_t n) {
    memset(xml, 0, sizeof(*xml)); xml->p = text; xml->end = text + n;
    if (memchr(text, 0, n)) xml->failed = true;
    if (n >= 3 && !memcmp(text, "\xef\xbb\xbf", 3)) xml->p += 3;
}

/* ---- ZIP 路径及内容 / ZIP paths and content ---- */

static bool resolve_path(const char *base, const char *href, char out[EPUB_PATH_CAP]) {
    char decoded[EPUB_PATH_CAP]; size_t used = 0;
    for (size_t i = 0; href[i] && href[i] != '#'; ++i) {
        unsigned char c = (unsigned char)href[i];
        if (c == '%') {
            if (!href[i + 1] || !href[i + 2]) return false;
            int a = hex(href[i + 1]), b = hex(href[i + 2]); if (a < 0 || b < 0) return false;
            c = (unsigned char)((a << 4) | b); i += 2;
        }
        if (c < 32 || c == 127 || c == '\\' || c == ':' || c == '?' || used + 1 >= sizeof(decoded)) return false;
        decoded[used++] = (char)c;
    }
    decoded[used] = 0;
    if (!used) {
        if (href[0] != '#' || !base[0] || strlen(base) >= EPUB_PATH_CAP) return false;
        strcpy(out, base); return true;
    }
    if (decoded[0] == '/') return false;
    size_t length = 0;
    const char *slash = strrchr(base, '/'); if (slash) length = (size_t)(slash - base);
    if (length >= EPUB_PATH_CAP) return false;
    memcpy(out, base, length);
    for (size_t i = 0; decoded[i];) {
        size_t start = i; while (decoded[i] && decoded[i] != '/') ++i;
        size_t n = i - start; if (decoded[i]) ++i;
        if (!n || (n == 1 && decoded[start] == '.')) continue;
        if (n == 2 && decoded[start] == '.' && decoded[start + 1] == '.') {
            if (!length) return false;
            while (length && out[length - 1] != '/') --length;
            if (length) --length;
            continue;
        }
        if (length + (length != 0) + n >= EPUB_PATH_CAP) return false;
        if (length) out[length++] = '/';
        memcpy(out + length, decoded + start, n); length += n;
    }
    out[length] = 0; return length != 0;
}
static esp_err_t load_entry(book_epub_t *book, int index, char **out, size_t *len) {
    *out = NULL; *len = 0;
    if (index < 0) return ESP_ERR_NOT_FOUND;
    size_t n = zip_entry_size(book->zip, index); if (n > EPUB_ENTRY_MAX) return ESP_ERR_INVALID_SIZE;
    char *text = psram(n + 1); if (!text) return ESP_ERR_NO_MEM;
    esp_err_t err = zip_extract(book->zip, index, text, n);
    if (err != ESP_OK) { free(text); return err; }
    text[n] = 0; *out = text; *len = n; return ESP_OK;
}
static bool word(const char *list, const char *needle) {
    size_t n = strlen(needle);
    while (*list) {
        while (space(*list)) ++list;
        const char *start = list; while (*list && !space(*list)) ++list;
        if ((size_t)(list - start) == n && !memcmp(start, needle, n)) return true;
    }
    return false;
}
static esp_err_t container_path(book_epub_t *book, char out[EPUB_PATH_CAP]) {
    char *text; size_t len; esp_err_t err = load_entry(book, zip_find(book->zip, "META-INF/container.xml"), &text, &len);
    if (err != ESP_OK) return err;
    xml_t xml; xml_reader(&xml, text, len); token_t t; bool found = false, root = false;
    while (xml_next(&xml, &t)) if (t.kind == XML_OPEN) {
        if (t.depth == 1 && local_name(t.name, "container")) root = true;
        if (root && local_name(t.name, "rootfile") && !found) {
            char href[EPUB_PATH_CAP], media[80];
            if (!attribute(t, "full-path", href, sizeof(href)) || !attribute(t, "media-type", media, sizeof(media))) { xml.failed = true; break; }
            if ((!media[0] || !strcmp(media, "application/oebps-package+xml")) && href[0]) {
                if (!resolve_path("", href, out)) { xml.failed = true; break; } found = true;
            }
        }
    }
    free(text); return !xml.failed && root && found ? ESP_OK : ESP_ERR_INVALID_ARG;
}

/* ---- manifest 与 spine / Manifest and spine ---- */

static uint32_t item_hash(const char *id) {
    uint32_t hash = 2166136261u;
    for (const unsigned char *p = (const unsigned char *)id; *p; ++p)
        hash = (hash ^ *p) * 16777619u;
    return hash;
}
static int item_find(const item_t *items, const uint16_t *slots, size_t mask, const char *id) {
    size_t slot = item_hash(id) & mask;
    while (slots[slot]) {
        int index = slots[slot] - 1;
        if (!strcmp(items[index].id, id)) return index;
        slot = (slot + 1) & mask;
    }
    return -1;
}
static size_t package_child_count(const char *text, size_t len,
                                  const char *section, const char *child) {
    xml_t xml; token_t t; size_t depth = 0, count = 0;
    xml_reader(&xml, text, len);
    while (xml_next(&xml, &t)) {
        if (t.kind == XML_OPEN && local_name(t.name, section)) depth = t.depth;
        if (t.kind == XML_CLOSE && t.depth == depth) depth = 0;
        if (t.kind == XML_OPEN && depth && t.depth == depth + 1 && local_name(t.name, child)) ++count;
    }
    return xml.failed ? 0 : count;
}
static bool language_tag_matches(span_t value, const char *language) {
    while (value.n && space(*value.p)) { ++value.p; --value.n; }
    while (value.n && space(value.p[value.n - 1])) --value.n;
    size_t n = strlen(language);
    return value.n >= n && !strncasecmp(value.p, language, n) &&
           (value.n == n || value.p[n] == '-');
}
static esp_err_t package_parse(book_epub_t *book, const char *opf, char ncx[EPUB_PATH_CAP], char nav[EPUB_PATH_CAP]) {
    char *text; size_t len; esp_err_t err = load_entry(book, zip_find(book->zip, opf), &text, &len);
    if (err != ESP_OK) return err;
    size_t manifest_capacity = package_child_count(text, len, "manifest", "item");
    size_t chapter_capacity = package_child_count(text, len, "spine", "itemref");
    if (!manifest_capacity || manifest_capacity > EPUB_MANIFEST_MAX ||
        !chapter_capacity || chapter_capacity > EPUB_CHAPTER_MAX) {
        free(text); return ESP_ERR_INVALID_SIZE;
    }
    item_t *items = psram(manifest_capacity * sizeof(*items));
    size_t slot_count = 16;
    while (slot_count < manifest_capacity * 2) slot_count *= 2;
    uint16_t *slots = psram(slot_count * sizeof(*slots));
    book->chapters = psram(chapter_capacity * sizeof(*book->chapters));
    if (!items || !slots || !book->chapters) {
        free(items); free(slots); free(text); return ESP_ERR_NO_MEM;
    }
    memset(slots, 0, slot_count * sizeof(*slots));
    memset(book->chapters, 0, chapter_capacity * sizeof(*book->chapters));
    book->chapter_capacity = chapter_capacity;
    size_t count = 0, manifest_depth = 0; bool root = false;
    bool metadata = false, language_tag = false;
    bool declares_english = false, declares_vietnamese = false, other_language = false;
    xml_t xml; xml_reader(&xml, text, len); token_t t;
    while (xml_next(&xml, &t)) {
        if (t.kind == XML_OPEN && t.depth == 1 && local_name(t.name, "package")) root = true;
        if (t.depth == 2 && local_name(t.name, "metadata")) metadata = t.kind == XML_OPEN;
        if (metadata && t.depth == 3 && t.kind != XML_TEXT && local_name(t.name, "language"))
            language_tag = t.kind == XML_OPEN && !t.empty;
        if (language_tag && t.kind == XML_TEXT && t.depth == 3) {
            if (language_tag_matches(t.text, "en")) declares_english = true;
            else if (language_tag_matches(t.text, "vi") || language_tag_matches(t.text, "vie")) declares_vietnamese = true;
            else other_language = true;
        }
        if (t.kind == XML_OPEN && local_name(t.name, "manifest")) manifest_depth = t.depth;
        if (t.kind == XML_CLOSE && t.depth == manifest_depth) manifest_depth = 0;
        if (t.kind != XML_OPEN || !manifest_depth || t.depth != manifest_depth + 1 || !local_name(t.name, "item")) continue;
        if (count == manifest_capacity) { err = ESP_ERR_INVALID_SIZE; break; }
        item_t *item = &items[count]; memset(item, 0, sizeof(*item));
        char href[EPUB_PATH_CAP], media[80], properties[256];
        char resolved[EPUB_PATH_CAP];
        if (!attribute(t, "id", item->id, sizeof(item->id)) || !attribute(t, "href", href, sizeof(href)) || !attribute(t, "media-type", media, sizeof(media)) || !attribute(t, "properties", properties, sizeof(properties)) || !item->id[0] || !href[0] || item_find(items, slots, slot_count - 1, item->id) >= 0 || !resolve_path(opf, href, resolved)) { err = ESP_ERR_INVALID_ARG; break; }
        item->zip_index = zip_find(book->zip, resolved);
        item->nav = word(properties, "nav"); item->ncx = !strcmp(media, "application/x-dtbncx+xml");
        item->html = !strcmp(media, "application/xhtml+xml") || !strcmp(media, "text/html");
        size_t slot = item_hash(item->id) & (slot_count - 1);
        while (slots[slot]) slot = (slot + 1) & (slot_count - 1);
        slots[slot] = (uint16_t)(++count);
    }
    if (xml.failed || !root || !count) err = ESP_ERR_INVALID_ARG;
    book->english_hint = declares_english && !declares_vietnamese && !other_language;
    book->vietnamese_hint = declares_vietnamese && !declares_english && !other_language;
    if (err == ESP_OK) {
        for (size_t i = 0; i < count; ++i) {
            const char *name = zip_entry_name(book->zip, items[i].zip_index);
            if (!nav[0] && items[i].nav && name) strcpy(nav, name);
            if (!ncx[0] && items[i].ncx && name) strcpy(ncx, name);
        }
        xml_reader(&xml, text, len); size_t spine_depth = 0; bool seen_spine = false;
        while (xml_next(&xml, &t)) {
            if (t.kind == XML_OPEN && local_name(t.name, "spine")) {
                if (seen_spine) { err = ESP_ERR_INVALID_ARG; break; }
                seen_spine = true; spine_depth = t.depth; char toc[EPUB_ID_CAP];
                if (!attribute(t, "toc", toc, sizeof(toc))) { err = ESP_ERR_INVALID_ARG; break; }
                int index = item_find(items, slots, slot_count - 1, toc);
                const char *name = index >= 0 ? zip_entry_name(book->zip, items[index].zip_index) : NULL;
                if (name && items[index].ncx) strcpy(ncx, name);
            }
            if (t.kind == XML_CLOSE && t.depth == spine_depth) spine_depth = 0;
            if (t.kind != XML_OPEN || !spine_depth || t.depth != spine_depth + 1 || !local_name(t.name, "itemref")) continue;
            if (book->count == book->chapter_capacity) { err = ESP_ERR_INVALID_SIZE; break; }
            char id[EPUB_ID_CAP]; if (!attribute(t, "idref", id, sizeof(id))) { err = ESP_ERR_INVALID_ARG; break; }
            int item_index = item_find(items, slots, slot_count - 1, id);
            if (item_index < 0 || !items[item_index].html) { err = ESP_ERR_NOT_SUPPORTED; break; }
            int entry = items[item_index].zip_index;
            if (entry < 0) { err = ESP_ERR_NOT_FOUND; break; }
            size_t bytes = zip_entry_size(book->zip, entry);
            if (bytes > EPUB_ENTRY_MAX || bytes > UINT32_MAX - book->total) { err = ESP_ERR_INVALID_SIZE; break; }
            chapter_t *chapter = &book->chapters[book->count]; chapter->zip_index = entry; chapter->offset = book->total;
            char fallback[EPUB_TITLE_CAP];
            snprintf(fallback, sizeof(fallback), "第 %u 节", (unsigned)book->count + 1);
            chapter->title = text_intern_cap(book, fallback, sizeof(fallback));
            book->total += (uint32_t)bytes; ++book->count;
        }
        if (xml.failed || !book->count) err = ESP_ERR_INVALID_ARG;
    }
    free(slots); free(items); free(text); return err;
}

/* ---- NCX 与 EPUB 3 导航 / NCX and EPUB 3 navigation ---- */

static bool front_matter_title(const char *title);
static bool front_matter_path(const char *path);
static void assign_title(book_epub_t *book, const int16_t *chapter_by_zip,
                         const char *base, const char *href,
                         char title[EPUB_TITLE_CAP], size_t slot) {
    size_t n = strlen(title); while (n && title[n - 1] == ' ') title[--n] = 0;
    if (!n || !href[0] || slot >= EPUB_NAV_MAX) return;
    char path[EPUB_PATH_CAP]; if (!resolve_path(base, href, path)) return;
    int index = zip_find(book->zip, path); if (index < 0) return;
    size_t first = chapter_by_zip ?
        (chapter_by_zip[index] >= 0 ? (size_t)chapter_by_zip[index] : book->count) : 0;
    for (size_t i = first; i < book->count; ++i) if (book->chapters[i].zip_index == index) {
        nav_entry_t *entry = &book->navigation[slot];
        // href 不带 # 时锚点不会被写；指针字段必须先清空，否则留下的是野指针。
        // An href without a # leaves the anchor unwritten; a pointer field has to start null or
        // it stays wild.
        entry->title = NULL;
        entry->anchor = "";
        const char *fragment = strchr(href, '#');
        entry->chapter = (uint16_t)i;
        entry->title = text_intern_cap(book, title, EPUB_TITLE_CAP);
        if (fragment && fragment[1]) {
            char anchor[EPUB_ID_CAP];
            size_t used = 0;
            for (const char *p = fragment + 1; *p && used + 1 < sizeof(anchor); ++p) {
                if (*p == '%' && p[1] && p[2]) {
                    int a = hex(p[1]), b = hex(p[2]);
                    if (a >= 0 && b >= 0) { anchor[used++] = (char)((a << 4) | b); p += 2; continue; }
                }
                anchor[used++] = *p;
            }
            anchor[used] = 0;
            entry->anchor = text_intern_cap(book, anchor, sizeof(anchor));
        }
        entry->valid = entry->title && entry->anchor;
        if (!entry->valid) return;
        if (!book->chapters[i].titled ||
            (front_matter_title(book->chapters[i].title) && !front_matter_title(title))) {
            book->chapters[i].title = text_intern_cap(book, title, EPUB_TITLE_CAP);
            book->chapters[i].titled = true;
            book->chapters[i].nav_titled = true;
        }
        return;
    }
}
typedef struct {
    size_t depth, label_depth; ///< 节点与标签深度 / Node and label depths
    size_t slot;
    char href[EPUB_PATH_CAP]; ///< 内容目标 / Content target
    char title[EPUB_TITLE_CAP]; ///< 当前节点标题 / Current node title
} nav_node_t;
static bool nav_is_toc(token_t t) {
    char value[128];
    return (attribute(t, "epub:type", value, sizeof(value)) && word(value, "toc")) ||
           (attribute(t, "type", value, sizeof(value)) && word(value, "toc")) ||
           (attribute(t, "role", value, sizeof(value)) && word(value, "doc-toc"));
}
static esp_err_t navigation_parse(book_epub_t *book, const char *path, bool ncx) {
    char *text; size_t len; esp_err_t err = load_entry(book, zip_find(book->zip, path), &text, &len);
    if (err != ESP_OK) return err;
    if (ncx && !book->navigation) {
        // NCX 的节点数可先数出，避免大书目录反复扩容时同时占住新旧两块 PSRAM。
        // Count NCX nodes first to avoid holding old and new PSRAM arrays during growth.
        xml_t scan; token_t node; size_t expected = 0;
        xml_reader(&scan, text, len);
        while (xml_next(&scan, &node))
            if (node.kind == XML_OPEN && local_name(node.name, "navPoint") && ++expected > EPUB_NAV_MAX) break;
        if (!scan.failed && expected && expected <= EPUB_NAV_MAX) {
            book->navigation = psram(expected * sizeof(*book->navigation));
            if (book->navigation) {
                book->navigation_capacity = expected;
                // 标题和锚点现在是指针：没被显式写过的条目必须是空指针而不是野指针。
                // Titles and anchors are pointers now, so entries that never get written must be
                // null rather than wild.
                memset(book->navigation, 0, expected * sizeof(*book->navigation));
            }
        }
    }
    bool explicit_toc = false;
    if (!ncx) {
        xml_t scan; token_t candidate;
        xml_reader(&scan, text, len);
        while (xml_next(&scan, &candidate))
            if (candidate.kind == XML_OPEN && local_name(candidate.name, "nav") && nav_is_toc(candidate))
                explicit_toc = true;
        if (scan.failed) { free(text); return ESP_ERR_INVALID_ARG; }
    }
    nav_node_t *nodes = psram(sizeof(*nodes) * EPUB_XML_DEPTH);
    if (!nodes) { free(text); return ESP_ERR_NO_MEM; }
    size_t zip_count = zip_entry_count(book->zip);
    int16_t *chapter_by_zip = psram(zip_count * sizeof(*chapter_by_zip));
    if (chapter_by_zip) {
        memset(chapter_by_zip, 0xff, zip_count * sizeof(*chapter_by_zip));
        for (size_t i = 0; i < book->count; ++i)
            if (chapter_by_zip[book->chapters[i].zip_index] < 0)
                chapter_by_zip[book->chapters[i].zip_index] = (int16_t)i;
    }
    // Keep the TOC rollback bitmap in PSRAM: this call runs under the UI task.
    // 目录回退位图放在 PSRAM，避免和界面事件栈叠加。
    unsigned char *previously_titled = psram(EPUB_CHAPTER_MAX / 8);
    uint16_t *remap = psram(EPUB_NAV_MAX * sizeof(*remap));
    if (!previously_titled || !remap) {
        free(remap); free(previously_titled);
        free(chapter_by_zip); free(nodes); free(text);
        return ESP_ERR_NO_MEM;
    }
    memset(previously_titled, 0, EPUB_CHAPTER_MAX / 8);
    for (size_t i = 0; i < book->count; ++i) if (book->chapters[i].titled) previously_titled[i / 8] |= (unsigned char)(1u << (i % 8));
    size_t original_count = book->authored_count;
    size_t count = 0, toc_depth = 0; bool fallback_used = false;
    uint16_t list_item[EPUB_XML_DEPTH] = {0};
    uint8_t list_depth[EPUB_XML_DEPTH];
    size_t list_count = 0;
    xml_t xml; xml_reader(&xml, text, len); token_t t;
    while (xml_next(&xml, &t)) {
        if (!ncx && t.kind == XML_OPEN && local_name(t.name, "nav")) {
            if (!t.empty && (nav_is_toc(t) || (!explicit_toc && !fallback_used))) {
                toc_depth = t.depth;
                if (!explicit_toc) fallback_used = true;
            }
        }
        if (!ncx && t.kind == XML_CLOSE && t.depth == toc_depth) toc_depth = 0;
        if (!ncx && toc_depth && local_name(t.name, "li")) {
            if (t.kind == XML_OPEN && !t.empty && list_count < EPUB_XML_DEPTH) {
                list_depth[list_count] = (uint8_t)t.depth;
                list_item[list_count++] = 0;
            } else if (t.kind == XML_CLOSE && list_count && t.depth == list_depth[list_count - 1]) {
                --list_count;
            }
        }
        bool node_open = t.kind == XML_OPEN && (ncx ? local_name(t.name, "navPoint") : toc_depth && local_name(t.name, "a"));
        if (node_open) {
            if (count == EPUB_XML_DEPTH || book->authored_count == EPUB_NAV_MAX) { xml.failed = true; break; }
            if (!nav_reserve(book, book->authored_count + 1)) { err = ESP_ERR_NO_MEM; break; }
            nav_node_t *node = &nodes[count++]; memset(node, 0, sizeof(*node)); node->depth = t.depth;
            node->slot = book->authored_count++;
            memset(&book->navigation[node->slot], 0, sizeof(*book->navigation));
            book->navigation[node->slot].source_offset = UINT32_MAX;
            if (ncx && count > 1) book->navigation[node->slot].parent = (uint16_t)(nodes[count - 2].slot + 1);
            if (!ncx && list_count) {
                for (size_t i = list_count - 1; i > 0; --i) {
                    if (!list_item[i - 1]) continue;
                    book->navigation[node->slot].parent = list_item[i - 1];
                    break;
                }
                if (!list_item[list_count - 1]) list_item[list_count - 1] = (uint16_t)(node->slot + 1);
            }
            if (!ncx) { node->label_depth = t.depth; if (!attribute(t, "href", node->href, sizeof(node->href))) { xml.failed = true; break; } }
            if (t.empty) --count;
            continue;
        }
        if (!count) continue;
        nav_node_t *node = &nodes[count - 1];
        if (ncx && t.kind == XML_OPEN && local_name(t.name, "navLabel")) node->label_depth = t.depth;
        if (t.kind == XML_TEXT && node->label_depth && !decode(t.text, node->title, sizeof(node->title), true, t.cdata)) { xml.failed = true; break; }
        if (ncx && t.kind == XML_OPEN && local_name(t.name, "content")) {
            if (!attribute(t, "src", node->href, sizeof(node->href))) { xml.failed = true; break; }
            assign_title(book, chapter_by_zip, path, node->href, node->title, node->slot);
        }
        if (t.kind == XML_CLOSE && t.depth == node->label_depth) node->label_depth = 0;
        if (t.kind == XML_CLOSE && t.depth == node->depth) {
            assign_title(book, chapter_by_zip, path, node->href, node->title, node->slot); --count;
        }
    }
    if (xml.failed || err != ESP_OK) {
        if (xml.failed) err = ESP_ERR_INVALID_ARG;
        book->authored_count = original_count;
        // 损坏目录不留下部分命名，确保备用目录可完整接管。/ A broken TOC leaves no partial labels so fallback navigation can take over fully.
        for (size_t i = 0; i < book->count; ++i) if (!(previously_titled[i / 8] & (1u << (i % 8)))) {
            book->chapters[i].titled = false;
            book->chapters[i].nav_titled = false;
            char fallback[EPUB_TITLE_CAP];
            snprintf(fallback, sizeof(fallback), "第 %u 节", (unsigned)i + 1);
            book->chapters[i].title = text_intern_cap(book, fallback, sizeof(fallback));
        }
    }
    if (err == ESP_OK) {
        size_t write = original_count;
        for (size_t i = original_count; i < book->authored_count; ++i) {
            nav_entry_t entry = book->navigation[i];
            if (entry.parent > original_count) entry.parent = remap[entry.parent - 1];
            remap[i] = entry.parent;
            if (!entry.valid) continue;
            remap[i] = (uint16_t)(write + 1);
            book->navigation[write++] = entry;
        }
        book->authored_count = write;
    }
    free(remap); free(previously_titled); free(chapter_by_zip); free(nodes); free(text); return err;
}

// 统计正式目录覆盖的正文文件；不完整 NCX 不能仅凭首条有效项屏蔽更完整的 NAV。
// Count distinct spine files referenced by an authored directory. A short NCX must not
// suppress a more complete EPUB 3 NAV just because its first entry was valid.
static size_t navigation_coverage(const book_epub_t *book) {
    uint8_t *covered = psram(EPUB_CHAPTER_MAX / 8);
    if (!covered) return 0;
    memset(covered, 0, EPUB_CHAPTER_MAX / 8);
    size_t count = 0;
    for (size_t i = 0; i < book->authored_count; ++i) {
        const nav_entry_t *entry = &book->navigation[i];
        if (!entry->valid || entry->chapter >= book->count) continue;
        size_t chapter = entry->chapter;
        uint8_t bit = (uint8_t)(1u << (chapter % 8));
        if (!(covered[chapter / 8] & bit)) {
            covered[chapter / 8] |= bit;
            ++count;
        }
    }
    free(covered);
    return count;
}

static size_t navigation_entries_for_chapter(const nav_entry_t *items, size_t count,
                                             uint16_t chapter) {
    size_t found = 0;
    for (size_t i = 0; i < count; ++i)
        if (items[i].valid && items[i].chapter == chapter) ++found;
    return found;
}

static bool navigation_same_target(const nav_entry_t *a, const nav_entry_t *b,
                                   size_t a_chapter_entries, size_t b_chapter_entries) {
    if (a->chapter != b->chapter) return false;
    if (!strcmp(a->anchor, b->anchor)) return true;
    // 若某格式没有锚点，而两边在该文件都只有一条，视作相同章节。
    // One format may omit a fragment for a file containing just one chapter.
    return (!a->anchor[0] || !b->anchor[0]) &&
           a_chapter_entries == 1 && b_chapter_entries == 1;
}

// NAV 提供基本顺序，再按正文顺序插入仅见于 NCX 的目标。
// NAV supplies the book's reading order; retain NCX-only targets in spine order.
static void navigation_merge(book_epub_t *book, book_epub_t *nav_book) {
    nav_entry_t *ncx = book->navigation;
    size_t ncx_count = book->authored_count;
    uint16_t *ncx_map = heap_caps_calloc(ncx_count, sizeof(*ncx_map), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!ncx_map) return;
    book->navigation = nav_book->navigation;
    book->authored_count = nav_book->authored_count;
    book->navigation_capacity = nav_book->navigation_capacity;
    nav_book->navigation = NULL;
    nav_book->authored_count = nav_book->navigation_capacity = 0;
    for (size_t i = 0; i < ncx_count && book->authored_count < EPUB_NAV_MAX; ++i) {
        const nav_entry_t *candidate = &ncx[i];
        if (!candidate->valid) continue;
        uint16_t parent = candidate->parent ? ncx_map[candidate->parent - 1] : 0;
        size_t ncx_entries = navigation_entries_for_chapter(ncx, ncx_count, candidate->chapter);
        size_t nav_entries = navigation_entries_for_chapter(book->navigation,
                                                            book->authored_count, candidate->chapter);
        bool duplicate = false;
        for (size_t j = 0; j < book->authored_count; ++j) {
            if (navigation_same_target(candidate, &book->navigation[j], ncx_entries, nav_entries)) {
                if (!candidate->anchor[0] && !book->navigation[j].anchor[0] &&
                    ncx_entries > 1 && nav_entries > 1 && strcmp(candidate->title, book->navigation[j].title))
                    continue;
                uint16_t nav_parent = book->navigation[j].parent;
                // 同一文件只有一项时，优先保留带锚点的链接。/ Keep the explicit fragment when only one entry exists per file.
                if (candidate->anchor[0] || !book->navigation[j].anchor[0])
                    book->navigation[j] = *candidate;
                book->navigation[j].parent = nav_parent ? nav_parent : parent <= j ? parent : 0;
                ncx_map[i] = (uint16_t)(j + 1);
                duplicate = true;
                break;
            }
        }
        if (duplicate) continue;
        if (!nav_reserve(book, book->authored_count + 1)) {
            // 内存不足时保留原 NCX，避免用残缺的合并结果替换它。
            // Keep the original NCX if the union cannot fit in memory.
            free(book->navigation);
            book->navigation = ncx;
            book->authored_count = ncx_count;
            book->navigation_capacity = ncx_count;
            free(ncx_map);
            return;
        }
        size_t at = parent;
        for (size_t j = parent; j < book->authored_count; ++j) {
            uint16_t ancestor = book->navigation[j].parent;
            while (ancestor && ancestor != parent) ancestor = book->navigation[ancestor - 1].parent;
            if (parent ? ancestor == parent : book->navigation[j].chapter <= candidate->chapter)
                at = j + 1;
        }
        for (size_t j = 0; j < book->authored_count; ++j)
            if (book->navigation[j].parent > at) ++book->navigation[j].parent;
        for (size_t j = 0; j < i; ++j)
            if (ncx_map[j] > at) ++ncx_map[j];
        memmove(book->navigation + at + 1, book->navigation + at,
                (book->authored_count - at) * sizeof(*book->navigation));
        book->navigation[at] = *candidate;
        book->navigation[at].parent = parent;
        ncx_map[i] = (uint16_t)(at + 1);
        ++book->authored_count;
    }
    free(ncx_map);
    free(ncx);
}

/* ---- 后端公共接口 / Backend public interface ---- */

esp_err_t book_epub_open(const char *path, book_epub_t **out) {
    if (!out) return ESP_ERR_INVALID_ARG;
    *out = NULL; if (!path || !*path) return ESP_ERR_INVALID_ARG;
    book_epub_t *book = psram(sizeof(*book)); if (!book) return ESP_ERR_NO_MEM;
    memset(book, 0, sizeof(*book));
    if (strlen(path) < sizeof(book->source_path)) strcpy(book->source_path, path);
    char (*paths)[EPUB_PATH_CAP] = psram(3 * EPUB_PATH_CAP);
    if (!paths) { free(book); return ESP_ERR_NO_MEM; }
    memset(paths, 0, 3 * EPUB_PATH_CAP);
    char *opf = paths[0], *ncx = paths[1], *nav = paths[2];
    esp_err_t err = zip_open(path, &book->zip);
    if (err == ESP_OK) (void)book_index_cache_read_language(path, &book->language);
    if (err == ESP_OK && epub_cache_load(path, book)) {
        free(paths);
        *out = book;
        return ESP_OK;
    }
    if (err == ESP_OK) err = container_path(book, opf);
    if (err == ESP_OK) err = package_parse(book, opf, ncx, nav);
    if (err == ESP_OK) {
        // NCX 有缺项时补入 NAV 的有效目标；两者都不可用时按 spine 生成备用目录。
        // Complete a partial NCX from NAV; spine remains the fallback.
        if (ncx[0]) (void)navigation_parse(book, ncx, true);
        if (nav[0] && !book->authored_count) (void)navigation_parse(book, nav, false);
        // 小书也核对同一正文文件内的多个锚点；大书仅在 NCX 缺正文文件时额外解析 NAV。
        // Check intra-file anchors for small books; avoid a second full TOC parse on large complete books.
        else if (nav[0] && (book->count <= 256 || navigation_coverage(book) < book->count)) {
            book_epub_t *nav_book = psram(sizeof(*nav_book));
            if (nav_book) {
                memset(nav_book, 0, sizeof(*nav_book));
                nav_book->zip = book->zip;
                nav_book->chapters = book->chapters;
                nav_book->count = book->count;
                // 标题要写进主书的池：nav_book 合并之后就被丢掉，它自己池里的字符串会跟着悬空。
                // Titles go into the main book's pool: nav_book is dropped right after the merge
                // and strings in a pool of its own would dangle with it.
                nav_book->text_blocks = book->text_blocks;
                nav_book->text_last = book->text_last;
                esp_err_t nav_err = navigation_parse(nav_book, nav, false);
                if (nav_err == ESP_OK && nav_book->authored_count)
                    navigation_merge(book, nav_book);
                // 解析可能推进了池的尾块，两个指针都要还回主书。
                // Parsing may have advanced the pool's tail, so both pointers go back.
                book->text_blocks = nav_book->text_blocks;
                book->text_last = nav_book->text_last;
                free(nav_book->navigation);
                free(nav_book);
            }
        }
        if (book->navigation) {
            if (!book->authored_count) { free(book->navigation); book->navigation = NULL; book->navigation_capacity = 0; }
            else {
                nav_entry_t *compact = heap_caps_realloc(book->navigation,
                    book->authored_count * sizeof(*book->navigation), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
                if (compact) { book->navigation = compact; book->navigation_capacity = book->authored_count; }
            }
        }
        epub_cache_save(path, book);
    }
    free(paths);
    if (err != ESP_OK) { book_epub_close(book); return err; }
    *out = book; return ESP_OK;
}
void book_epub_close(book_epub_t *book) {
    if (!book) return;
    if (book->headings_dirty && book->source_path[0]) epub_cache_save(book->source_path, book);
    if (book->language_dirty && book->source_path[0])
        book_index_cache_write_language(book->source_path, book->language);
    zip_close(book->zip); text_pool_free(book); free(book->visible_index); free(book->navigation);
    free(book->subtoc_prefix); free(book->subtoc_items);
    free(book->outline_index); free(book->outline);
    free(book->manifest_html); free(book->chapters); free(book);
}
size_t book_epub_chapter_count(const book_epub_t *book) { return book ? book->count : 0; }
static bool localized_cover_label(const char *text, size_t bytes) {
    static const char *const labels[] = {"简介", "内容简介", "内容提要", "作者简介", "书籍简介"};
    for (size_t i = 0; i < sizeof(labels) / sizeof(labels[0]); ++i)
        if (bytes == strlen(labels[i]) && !memcmp(text, labels[i], bytes)) return true;
    return false;
}

static bool english_cover_with_local_label(const book_epub_t *book, size_t chapter, const html_text_t *text) {
    if (chapter != 0 || !text->image_count || !text->count || text->blocks[0].image < 0) return false;
    const chapter_t *first = &book->chapters[0];
    if (!front_matter_path(zip_entry_name(book->zip, first->zip_index)) &&
        !front_matter_title(first->title)) return false;
    // 只有独立的封面标签可忽略；至少一段英文正文；任何其他混排仍保留兼容档。
    // Ignore only a standalone cover label; require English prose and reject other mixed text.
    bool has_label = false, has_english_prose = false;
    for (size_t i = 1; i < text->count; ++i) {
        const blk_t *block = &text->blocks[i];
        if (block->image >= 0) continue;
        const char *start = text->utf8 + block->offset;
        if (!has_english_prose && localized_cover_label(start, block->len)) {
            has_label = true;
            continue;
        }
        content_language_t language = content_language_text(start, block->len, false);
        if (language == CONTENT_LANGUAGE_COMPATIBLE) return false;
        if (!block->heading && language == CONTENT_LANGUAGE_ENGLISH) has_english_prose = true;
    }
    return has_label && has_english_prose;
}

content_language_t book_epub_language_for_text(const book_epub_t *book, size_t chapter,
                                              const html_text_t *text, bool *localized_cover) {
    *localized_cover = false;
    if (book->vietnamese_hint) {
        content_language_t observed = content_language_text(text->utf8, text->len, false);
        return observed == CONTENT_LANGUAGE_COMPATIBLE ? observed : CONTENT_LANGUAGE_VIETNAMESE;
    }
    if (book->language == CONTENT_LANGUAGE_COMPATIBLE) return book->language;
    content_language_t observed = content_language_text(text->utf8, text->len, book->english_hint);
    if (observed == CONTENT_LANGUAGE_COMPATIBLE && english_cover_with_local_label(book, chapter, text)) {
        *localized_cover = true;
        return CONTENT_LANGUAGE_ENGLISH;
    }
    return observed == CONTENT_LANGUAGE_UNKNOWN ? book->language : observed;
}
void book_epub_remember_language(book_epub_t *book, content_language_t language) {
    // 越南语直接使用 OPF 标签，无需写入正文判定缓存。/ Tagged Vietnamese needs no inferred-language cache.
    if (book->vietnamese_hint || language == CONTENT_LANGUAGE_UNKNOWN || language == book->language) return;
    book->language = language;
    book->language_dirty = true;
}
// 目录缺项时只解析当前可见章节的标题，不在开书时解压所有章节。
// Resolve missing navigation labels lazily so opening a large book remains fast.
static void chapter_heading(book_epub_t *book, size_t i) {
    chapter_t *chapter = &book->chapters[i];
    if (chapter->titled || chapter->heading_checked) return;
    chapter->heading_checked = true;
    char *html = NULL; size_t len = 0;
    if (load_entry(book, chapter->zip_index, &html, &len) != ESP_OK) return;
    const char *end = html + (len < 65536 ? len : 65536);
    const char *at = html;
    while (at < end && *at) {
        const char *open = memchr(at, '<', (size_t)(end - at));
        if (!open || end - open < 4) break;
        if ((open[1] == 'h' || open[1] == 'H') && open[2] >= '1' && open[2] <= '3' &&
            (space(open[3]) || open[3] == '>')) {
            const char *body = memchr(open + 3, '>', (size_t)(end - open - 3));
            if (!body) break;
            ++body;
            char title[EPUB_TITLE_CAP] = "";
            const char *cursor = body;
            while (cursor < end && (size_t)(cursor - body) < 1024) {
                const char *tag = memchr(cursor, '<', (size_t)(end - cursor));
                if (!tag) break;
                if (!decode((span_t){cursor, (size_t)(tag - cursor)}, title, sizeof(title), true, false)) break;
                if (end - tag >= 4 && tag[1] == '/' && (tag[2] == 'h' || tag[2] == 'H') && tag[3] == open[2]) {
                    size_t n = strlen(title);
                    while (n && title[n - 1] == ' ') title[--n] = 0;
                    if (n) { chapter->title = text_intern_cap(book, title, EPUB_TITLE_CAP); chapter->titled = true; book->headings_dirty = true; }
                    break;
                }
                cursor = memchr(tag, '>', (size_t)(end - tag));
                if (!cursor) break;
                ++cursor;
            }
            if (chapter->titled) break;
        }
        at = open + 1;
    }
    free(html);
}

static bool front_matter_title(const char *title) {
    // 标题字段是指针：目录里没被写过的条目留的是空指针，这里先兜住。
    // The title field is a pointer now, and entries the parser never touched keep a null one.
    if (title == NULL) return false;
    static const char *const chinese[] = {
        "封面", "扉页", "书名页", "版权", "出版信息", "出版社", "作者信息",
        "作者简介", "关于作者", "图书信息", "书籍信息", "制作信息", NULL
    };
    static const char *const english[] = {
        "cover", "title page", "copyright", "publisher", "publication information",
        "about the author", "author information", "imprint", "colophon", NULL
    };
    while (*title == ' ' || *title == '\t') ++title;
    if (!strcmp(title, "作者") || !strcmp(title, "出版") || !strcmp(title, "出版者")) return true;
    for (int i = 0; chinese[i]; ++i)
        if (!strncmp(title, chinese[i], strlen(chinese[i]))) return true;
    for (int i = 0; english[i]; ++i)
        if (!strncasecmp(title, english[i], strlen(english[i]))) return true;
    return false;
}

static bool front_matter_path(const char *path) {
    const char *name = strrchr(path, '/');
    name = name ? name + 1 : path;
    static const char *const names[] = {
        "cover", "front", "titlepage", "copyright", "publisher", "imprint",
        "colophon", "bookinfo", "authorinfo", "metadata", NULL
    };
    for (int i = 0; names[i]; ++i)
        if (!strncasecmp(name, names[i], strlen(names[i]))) return true;
    return false;
}

static bool numbered_chapter_title(const char *title) {
    if (!strncasecmp(title, "Chapter", 7)) return true;
    return !strncmp(title, "第", strlen("第")) &&
           (strstr(title, "章") || strstr(title, "节"));
}

typedef struct {
    nav_entry_t *items;
    size_t count, capacity;
    // 正文标题扫描是临时的，它的字符串用一块自己的池，扫完随表一起释放。
    // The body-heading scan is temporary, so its strings get a pool of their own that is
    // released with the table.
    text_block_t *text_blocks, *text_last;
} body_headings_t;

static bool chinese_number(uint32_t cp) {
    if ((cp >= '0' && cp <= '9') || (cp >= 0xff10 && cp <= 0xff19)) return true;
    switch (cp) {
        case 0x3007: case 0x96f6: case 0x4e00: case 0x4e8c: case 0x4e09:
        case 0x56db: case 0x4e94: case 0x516d: case 0x4e03: case 0x516b:
        case 0x4e5d: case 0x5341: case 0x767e: case 0x5343: case 0x4e07:
        case 0x4e24: case 0x58f9: case 0x8d30: case 0x53c1: case 0x8086:
        case 0x4f0d: case 0x9646: case 0x67d2: case 0x634c: case 0x7396:
        case 0x62fe: case 0x4f70: case 0x4edf: return true;
        default: return false;
    }
}

static bool explicit_chapter_title(const char *title, bool heading_tag) {
    const char *p = title;
    while (*p == ' ' || *p == '\t' || !strncmp(p, "　", 3))
        p += *p == ' ' || *p == '\t' ? 1 : 3;
    if (strncmp(p, "第", 3)) return false;
    p += 3;
    while (*p == ' ' || *p == '\t' || !strncmp(p, "　", 3))
        p += *p == ' ' || *p == '\t' ? 1 : 3;
    unsigned digits = 0;
    while (*p && digits < 12) {
        uint32_t cp; size_t n = utf8_read(p, strlen(p), &cp);
        if (!n || !chinese_number(cp)) break;
        p += n; ++digits;
    }
    if (!digits) return false;
    while (*p == ' ' || *p == '\t' || !strncmp(p, "　", 3))
        p += *p == ' ' || *p == '\t' ? 1 : 3;
    uint32_t unit; size_t n = utf8_read(p, strlen(p), &unit);
    if (!n || (unit != 0x7ae0 && unit != 0x8282 && unit != 0x5377 &&
               unit != 0x56de && unit != 0x7bc7 && unit != 0x90e8 && unit != 0x96c6)) return false;
    p += n;
    size_t length = strlen(title);
    if (length > (heading_tag ? EPUB_TITLE_CAP - 1 : 96)) return false;
    // 普通段落必须像独立标题，防止“第一章说到……”被误作目录。
    // Plain paragraphs need a heading separator or a standalone chapter number.
    return heading_tag || !*p || *p == ' ' || *p == '\t' || *p == ':' ||
           !strncmp(p, "　", 3) || !strncmp(p, "：", 3) ||
           !strncmp(p, "、", 3) || *p == '-';
}

static bool body_heading_add(body_headings_t *found, size_t chapter, size_t source_offset,
                             const char *title) {
    if (found->count == EPUB_NAV_MAX) return false;
    if (found->count) {
        const nav_entry_t *last = &found->items[found->count - 1];
        if (last->chapter == chapter && !strcmp(last->title, title) &&
            source_offset >= last->source_offset && source_offset - last->source_offset < 1024)
            return true;
    }
    if (found->count == found->capacity) {
        size_t cap = found->capacity ? found->capacity * 2 : 16;
        if (cap > EPUB_NAV_MAX) cap = EPUB_NAV_MAX;
        nav_entry_t *items = heap_caps_realloc(found->items, cap * sizeof(*items),
                                                 MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!items) return false;
        found->items = items; found->capacity = cap;
    }
    nav_entry_t *entry = &found->items[found->count++];
    memset(entry, 0, sizeof(*entry));
    entry->chapter = (uint16_t)chapter;
    entry->source_offset = (uint32_t)source_offset;
    entry->valid = true;
    entry->anchor = "";
    entry->title = text_blocks_intern(&found->text_blocks, &found->text_last,
                                      title, strlen(title));
    if (entry->title == NULL) { --found->count; return false; }
    return true;
}

static bool body_headings_scan(book_epub_t *book, body_headings_t *found) {
    for (size_t chapter = 0; chapter < book->count; ++chapter) {
        const char *chapter_path = zip_entry_name(book->zip, book->chapters[chapter].zip_index);
        const char *name = strrchr(chapter_path, '/');
        name = name ? name + 1 : chapter_path;
        if (!strncasecmp(name, "toc.", 4) || !strncasecmp(name, "nav.", 4) ||
            !strncasecmp(name, "contents.", 9)) continue;
        char *html = NULL; size_t length = 0;
        if (load_entry(book, book->chapters[chapter].zip_index, &html, &length) != ESP_OK) return false;
        size_t before = found->count;
        xml_t xml; token_t t;
        xml_reader(&xml, html, length);
        size_t skipped = 0, candidate = 0, source_offset = 0;
        bool strong = false, label_ok = true;
        char title[EPUB_TITLE_CAP] = "";
        while (xml_next(&xml, &t)) {
            if (t.kind == XML_OPEN && (local_name(t.name, "head") ||
                local_name(t.name, "script") || local_name(t.name, "style") ||
                local_name(t.name, "nav"))) {
                if (!skipped && !t.empty) skipped = t.depth;
            }
            if (skipped) {
                if (t.kind == XML_CLOSE && t.depth == skipped) skipped = 0;
                continue;
            }
            if (t.kind == XML_OPEN && !candidate && !t.empty) {
                bool heading = local_name(t.name, "h1") || local_name(t.name, "h2") ||
                               local_name(t.name, "h3") || local_name(t.name, "h4");
                bool paragraph = local_name(t.name, "p");
                if (heading || paragraph) {
                    candidate = t.depth; strong = heading; label_ok = true;
                    source_offset = (size_t)(t.name.p - html - 1); title[0] = 0;
                }
            } else if (candidate && t.kind == XML_TEXT && t.depth >= candidate && label_ok) {
                label_ok = decode(t.text, title, sizeof(title), true, t.cdata);
            } else if (candidate && t.kind == XML_CLOSE && t.depth == candidate) {
                size_t n = strlen(title);
                while (n && title[n - 1] == ' ') title[--n] = 0;
                if (label_ok && explicit_chapter_title(title, strong) &&
                    !body_heading_add(found, chapter, source_offset, title)) {
                    free(html); return false;
                }
                candidate = 0;
            }
        }
        if (xml.failed) found->count = before;
        free(html);
    }
    return true;
}

static void body_headings_prepare(book_epub_t *book) {
    if (book->body_scanned) return;
    if (book->count > 256 && book->authored_count) return;
    size_t authored_visible = 0;
    for (size_t i = 0; i < book->authored_count; ++i) {
        const nav_entry_t *entry = &book->navigation[i];
        if (!entry->valid || front_matter_title(entry->title)) continue;
        // 只在原目录缺失或只有一个无锚点的占位项时生成正文目录。/ Generate a body TOC only without authored targets or with a single unanchored placeholder.
        if (++authored_visible > 1 || entry->anchor[0] ||
            (strcmp(entry->title, "全书") && strcasecmp(entry->title, "Entire book") &&
             strcasecmp(entry->title, "Whole book"))) return;
    }
    body_headings_t found = {0};
    if (!body_headings_scan(book, &found)) {
        free(found.items);
        text_blocks_free(&found.text_blocks, &found.text_last);
        return;
    }
    for (size_t i = 0; i < found.count; ++i) {
        nav_entry_t *entry = &found.items[i];
        chapter_t *chapter = &book->chapters[entry->chapter];
        if (i && found.items[i - 1].chapter == entry->chapter) continue;
        chapter->title = text_intern_cap(book, entry->title, EPUB_TITLE_CAP);
        chapter->titled = true;
        chapter->heading_checked = true;
    }
    size_t reference = authored_visible ? authored_visible : book->count;
    bool prefer_body = found.count &&
        (found.count >= 2 || reference <= 1) &&
        found.count * 4 >= reference * 3;
    if (prefer_body) {
        free(book->navigation);
        book->navigation = found.items;
        book->authored_count = found.count;
        book->navigation_capacity = found.capacity;
        found.items = NULL;
        // 池跟着条目一起交给主书：条目的标题指着这些块，池留在这里被释放就全悬空了。
        // The pool goes with the entries: their titles point into these blocks, and freeing the
        // pool here would dangle every one of them.
        if (found.text_blocks != NULL) {
            if (book->text_last != NULL) book->text_last->next = found.text_blocks;
            else book->text_blocks = found.text_blocks;
            book->text_last = found.text_last;
            found.text_blocks = NULL;
            found.text_last = NULL;
        }
    }
    free(found.items);
    text_blocks_free(&found.text_blocks, &found.text_last);
    book->body_scanned = true;
    if (book->source_path[0]) epub_cache_save(book->source_path, book);
}

static void outline_refresh(book_epub_t *book) {
    book->outline_count = 0;
    for (size_t i = 0; i < book->authored_count; ++i) {
        outline_entry_t *entry = &book->outline[i];
        if (!entry->position) continue;
        outline_entry_t *parent = entry->parent ? &book->outline[entry->parent - 1] : NULL;
        entry->shown = !parent || (parent->shown && parent->expanded);
        if (!entry->shown) {
            entry->row = parent->row;
            continue;
        }
        book->outline_index[book->outline_count++] = (uint16_t)(entry->position - 1);
        entry->row = (uint16_t)book->outline_count;
    }
}

static void outline_prepare(book_epub_t *book) {
    bool nested = false;
    for (size_t i = 0; i < book->authored_count; ++i)
        if (book->navigation[i].visible && book->navigation[i].parent) { nested = true; break; }
    if (!nested || !book->visible_index) return;
    book->outline = heap_caps_calloc(book->authored_count, sizeof(*book->outline), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    book->outline_index = psram(book->navigation_count * sizeof(*book->outline_index));
    if (!book->outline || !book->outline_index) {
        free(book->outline); book->outline = NULL;
        free(book->outline_index); book->outline_index = NULL;
        return;
    }
    uint16_t root_number = 0;
    for (size_t i = 0; i < book->navigation_count; ++i) {
        size_t raw = book->visible_index[i];
        outline_entry_t *entry = &book->outline[raw];
        entry->position = (uint16_t)(i + 1);
        uint16_t parent = book->navigation[raw].parent;
        while (parent && !book->navigation[parent - 1].visible) parent = book->navigation[parent - 1].parent;
        entry->parent = parent;
        if (parent) {
            outline_entry_t *group = &book->outline[parent - 1];
            entry->number = group->children++;
            entry->depth = (uint8_t)(group->depth + 1);
        } else entry->number = ++root_number;
    }
    outline_refresh(book);
}

static void navigation_prepare(book_epub_t *book) {
    if (!book || book->navigation_ready) return;
    body_headings_prepare(book);
    bool authored = book->authored_count != 0;
    size_t capacity = authored ? book->authored_count : book->count;
    book->visible_index = psram(capacity * sizeof(*book->visible_index));
    if (authored) {
        for (size_t i = 0; i < book->authored_count; ++i) {
            nav_entry_t *entry = &book->navigation[i];
            entry->visible = entry->valid && !front_matter_title(entry->title);
            if (entry->visible) {
                if (book->visible_index) book->visible_index[book->navigation_count] = (uint16_t)i;
                ++book->navigation_count;
            }
        }
        if (book->navigation_count) {
            outline_prepare(book);
            book->navigation_ready = true;
            return;
        }
        // 目录只含被筛掉的资料页时，仍给读者逐节导航。/ Fall back to the spine when every authored row was filtered out.
        free(book->navigation);
        book->navigation = NULL;
        book->authored_count = book->navigation_capacity = 0;
        free(book->visible_index);
        book->visible_index = psram(book->count * sizeof(*book->visible_index));
    }
    bool reached_chapters = false;
    for (size_t i = 0; i < book->count; ++i) {
        chapter_t *chapter = &book->chapters[i];
        // 无正式目录时仅检查书前少量正文题头，避免打开大 EPUB 时解压全部章节。
        // With no authored TOC, inspect only early headings instead of inflating every chapter.
        if (!reached_chapters && i < 6 && !chapter->titled) chapter_heading(book, i);
        bool front = front_matter_title(chapter->title) ||
                     (!chapter->titled && front_matter_path(zip_entry_name(book->zip, chapter->zip_index)));
        chapter->toc_visible = !front;
        if (chapter->toc_visible) {
            if (book->visible_index) book->visible_index[book->navigation_count] = (uint16_t)i;
            ++book->navigation_count;
        }
        if (!front && numbered_chapter_title(chapter->title)) reached_chapters = true;
    }
    book->navigation_ready = true;
}

size_t book_epub_navigation_count(book_epub_t *book) {
    navigation_prepare(book);
    return book ? book->navigation_count : 0;
}

size_t book_epub_navigation_chapter(book_epub_t *book, size_t position) {
    navigation_prepare(book);
    if (!book || position >= book->navigation_count) return SIZE_MAX;
    if (book->visible_index) {
        size_t index = book->visible_index[position];
        return book->authored_count ? book->navigation[index].chapter : index;
    }
    if (book->authored_count) {
        for (size_t i = 0; i < book->authored_count; ++i)
            if (book->navigation[i].visible && position-- == 0) return book->navigation[i].chapter;
        return SIZE_MAX;
    }
    for (size_t i = 0; i < book->count; ++i)
        if (book->chapters[i].toc_visible && position-- == 0) return i;
    return SIZE_MAX;
}

static nav_entry_t *navigation_entry(book_epub_t *book, size_t position) {
    navigation_prepare(book);
    if (!book || !book->authored_count || position >= book->navigation_count) return NULL;
    if (book->visible_index) return &book->navigation[book->visible_index[position]];
    for (size_t i = 0; i < book->authored_count; ++i)
        if (book->navigation[i].visible && position-- == 0) return &book->navigation[i];
    return NULL;
}

static outline_entry_t *outline_entry(book_epub_t *book, size_t position) {
    navigation_prepare(book);
    return book && book->outline && position < book->navigation_count ?
        &book->outline[book->visible_index[position]] : NULL;
}

size_t book_epub_outline_count(book_epub_t *book) {
    size_t count = book_epub_navigation_count(book);
    return book && book->outline ? book->outline_count : count;
}

size_t book_epub_outline_entry(book_epub_t *book, size_t row) {
    size_t count = book_epub_outline_count(book);
    return row >= count ? SIZE_MAX : book->outline ? book->outline_index[row] : row;
}

size_t book_epub_outline_row(book_epub_t *book, size_t position) {
    const outline_entry_t *entry = outline_entry(book, position);
    return entry ? (size_t)entry->row - 1 : position;
}

book_outline_item_t book_epub_outline_item(book_epub_t *book, size_t position) {
    const outline_entry_t *entry = outline_entry(book, position);
    return entry ? (book_outline_item_t){entry->depth, entry->number, entry->children != 0, entry->expanded} :
        (book_outline_item_t){.number = (unsigned)(position + 1)};
}

// 只补正式分部之间独立 XHTML 的开头题头；原目录及内部坐标不变。
// Supplement leading headings in separate XHTML files between authored section boundaries.
static size_t subtoc_end(book_epub_t *book, const nav_entry_t *parent) {
    if (!parent || !book->chapters[parent->chapter].nav_titled) return 0;
    for (size_t i = (size_t)(parent - book->navigation) + 1; i < book->authored_count; ++i) {
        const nav_entry_t *next = &book->navigation[i];
        if (!next->valid) continue;
        return next->chapter > parent->chapter + 1 &&
               next->chapter - parent->chapter <= BOOK_SUBTOC_MAX + 1 ? next->chapter : 0;
    }
    return 0;
}

bool book_epub_subtoc_expandable(book_epub_t *book, size_t position) {
    const nav_entry_t *entry = navigation_entry(book, position);
    return entry && entry->subtoc_first && entry->subtoc_first != UINT16_MAX;
}

enum { SUBTOC_PREFIX_BYTES = 8192 };

bool book_epub_subtoc_toggle(book_epub_t *book, size_t position) {
    outline_entry_t *outline = outline_entry(book, position);
    if (outline && outline->children) {
        outline->expanded = !outline->expanded;
        outline_refresh(book);
        return true;
    }
    if (!book_epub_subtoc_expandable(book, position)) return false;
    if (book->subtoc_parent == position && book->subtoc_items) {
        book->subtoc_open = !book->subtoc_open;
        return true;
    }
    const nav_entry_t *entry = navigation_entry(book, position);
    size_t limit = subtoc_end(book, entry);
    book_subheading_t *items = psram((limit - entry->subtoc_first) * sizeof(*items));
    if (!items) return false;
    free(book->subtoc_items);
    book->subtoc_items = items;
    book->subtoc_parent = position;
    book->subtoc_next = entry->subtoc_first;
    book->subtoc_end = limit;
    book->subtoc_count = 0;
    book->subtoc_open = true;
    book->subtoc_complete = false;
    return true;
}

static bool subtoc_heading(book_epub_t *book, size_t chapter, const char *tag,
                           const char *anchor, char *title, size_t capacity) {
    size_t length = 0;
    int index = book->chapters[chapter].zip_index;
    if (front_matter_path(zip_entry_name(book->zip, index)) ||
        zip_extract_prefix(book->zip, index, book->subtoc_prefix, SUBTOC_PREFIX_BYTES, &length) != ESP_OK)
        return false;
    xml_t xml;
    token_t t;
    xml_reader(&xml, book->subtoc_prefix, length);
    size_t body = 0, heading = 0;
    title[0] = 0;
    while (xml_next(&xml, &t)) {
        if (!body) {
            if (t.kind == XML_OPEN && local_name(t.name, "body")) body = t.depth;
            continue;
        }
        if (heading) {
            if (t.kind == XML_TEXT && !decode(t.text, title, capacity, true, t.cdata)) return false;
            if (t.kind != XML_CLOSE || t.depth != heading) continue;
            size_t n = strlen(title);
            while (n && title[n - 1] == ' ') title[--n] = 0;
            return n && !front_matter_title(title) && strcmp(title, "目录") &&
                   strcmp(title, "目次") && strcasecmp(title, "Contents") &&
                   strcasecmp(title, "Table of Contents");
        }
        if (t.kind == XML_OPEN && local_name(t.name, tag) && !t.empty) {
            if (anchor && *anchor) {
                char id[EPUB_ID_CAP];
                if (!attribute(t, "id", id, sizeof(id)) || strcmp(id, anchor)) return false;
            }
            heading = t.depth;
        } else if (t.kind == XML_OPEN && (local_name(t.name, "nav") ||
            local_name(t.name, "img") || local_name(t.name, "svg"))) return false;
        else if (t.kind == XML_CLOSE && t.depth == body) return false;
        else if (t.kind == XML_TEXT) {
            for (size_t i = 0; i < t.text.n; ++i) if (!space(t.text.p[i])) return false;
        }
    }
    return false;
}

static bool subtoc_child_heading(book_epub_t *book, size_t chapter, char title[BOOK_SUBTOC_TITLE_BYTES]) {
    return !book->chapters[chapter].nav_titled &&
        subtoc_heading(book, chapter, "h2", NULL, title, BOOK_SUBTOC_TITLE_BYTES);
}

static void copy_excerpt_heading(char out[BOOK_SUBTOC_TITLE_BYTES],const char *name) {
    size_t length = strnlen(name,BOOK_SUBTOC_TITLE_BYTES-1);
    while (length && ((unsigned char)name[length] & 0xc0) == 0x80) --length;
    memcpy(out,name,length);
    out[length] = 0;
}
bool book_epub_excerpt_heading(book_epub_t *book, size_t chapter, unsigned target,
                               char parent[BOOK_SUBTOC_TITLE_BYTES],
                               char title[BOOK_SUBTOC_TITLE_BYTES],
                               unsigned *section_chapter, size_t *section_offset) {
    if (!book || chapter >= book->count) return false;
    const nav_entry_t *entry = target && target <= book->authored_count ?
                               &book->navigation[target-1] : NULL;
    if (!entry) {
        for (size_t i=0; i<book->authored_count; ++i) {
            const nav_entry_t *row = &book->navigation[i];
            if (!row->valid || !row->title || front_matter_title(row->title) || row->chapter > chapter)
                continue;
            if (row->chapter == chapter && (row->anchor[0] || row->source_offset != UINT32_MAX))
                continue;
            if (!entry || row->chapter >= entry->chapter) entry = row;
        }
    }
    if (!entry || !entry->title || !entry->title[0]) return false;
    *section_chapter = entry->chapter;
    *section_offset = (unsigned)(entry - book->navigation) + 1;
    const nav_entry_t *ancestor = entry->parent && entry->parent <= book->authored_count ?
                                  &book->navigation[entry->parent-1] : NULL;
    if (ancestor && ancestor->title) {
        copy_excerpt_heading(parent,ancestor->title);
    } else if (chapter > entry->chapter && chapter < subtoc_end(book,entry) &&
               entry->subtoc_first != UINT16_MAX) {
        if (!book->subtoc_prefix) book->subtoc_prefix = psram(SUBTOC_PREFIX_BYTES);
        if (book->subtoc_prefix && subtoc_child_heading(book,chapter,title)) {
            char root[BOOK_SUBTOC_TITLE_BYTES];
            if (subtoc_heading(book,entry->chapter,"h1",entry->anchor,root,sizeof(root)) &&
                !strcmp(root,entry->title)) {
                memcpy(parent,root,strlen(root)+1);
                *section_chapter = (unsigned)chapter;
                *section_offset = 0;
                return true;
            }
        }
    }
    copy_excerpt_heading(title,entry->title);
    return true;
}

book_subtoc_update_t book_epub_subtoc_probe(book_epub_t *book, size_t position) {
    if (book_epub_outline_item(book, position).children) return BOOK_SUBTOC_IDLE;
    nav_entry_t *entry = navigation_entry(book, position);
    if (!entry || entry->subtoc_first) return BOOK_SUBTOC_IDLE;
    size_t limit = subtoc_end(book, entry);
    if (!limit) {
        entry->subtoc_first = UINT16_MAX;
        return BOOK_SUBTOC_IDLE;
    }
    if (!book->subtoc_prefix) book->subtoc_prefix = psram(SUBTOC_PREFIX_BYTES);
    if (!book->subtoc_prefix) return BOOK_SUBTOC_IDLE;
    // 每次至多读一个文件前缀；找到首个子项才显示展开符号。
    // Read at most one file prefix per step and advertise expansion only after finding a child.
    if (!book->subtoc_probe_next || book->subtoc_probe_parent != position) {
        book->subtoc_probe_parent = position;
        char title[EPUB_TITLE_CAP];
        if (subtoc_heading(book, entry->chapter, "h1", entry->anchor, title, sizeof(title)) &&
            !strcmp(title, entry->title)) book->subtoc_probe_next = entry->chapter + 1;
        else {
            entry->subtoc_first = UINT16_MAX;
            book->subtoc_probe_next = 0;
        }
    } else {
        size_t chapter = book->subtoc_probe_next++;
        char title[BOOK_SUBTOC_TITLE_BYTES];
        if (subtoc_child_heading(book, chapter, title)) {
            entry->subtoc_first = (uint16_t)chapter;
            book->subtoc_probe_next = 0;
            return BOOK_SUBTOC_REDRAW;
        }
        if (book->subtoc_probe_next >= limit) {
            entry->subtoc_first = UINT16_MAX;
            book->subtoc_probe_next = 0;
        }
    }
    return BOOK_SUBTOC_WORK;
}

bool book_epub_subtoc_step(book_epub_t *book) {
    if (!book || !book->subtoc_open || book->subtoc_complete) return false;
    size_t chapter = book->subtoc_next++;
    book_subheading_t *item = &book->subtoc_items[book->subtoc_count];
    if (subtoc_child_heading(book, chapter, item->title)) {
        item->chapter = (uint16_t)chapter;
        ++book->subtoc_count;
    }
    if (book->subtoc_next < book->subtoc_end) return false;
    if (!book->subtoc_count)
        navigation_entry(book, book->subtoc_parent)->subtoc_first = UINT16_MAX;
    book->subtoc_complete = true;
    return true;
}

book_subtoc_view_t book_epub_subtoc_view(const book_epub_t *book) {
    if (!book || !book->subtoc_open || (book->subtoc_complete && !book->subtoc_count))
        return (book_subtoc_view_t){.parent = SIZE_MAX};
    return (book_subtoc_view_t){book->subtoc_items, book->subtoc_complete ? book->subtoc_count : 0,
        book->subtoc_parent, !book->subtoc_complete};
}

esp_err_t book_epub_navigation_title(book_epub_t *book, size_t position, char *buf, size_t cap) {
    if (!buf || !cap) return ESP_ERR_INVALID_ARG;
    nav_entry_t *entry = navigation_entry(book, position);
    if (!entry) {
        size_t chapter = book_epub_navigation_chapter(book, position);
        return chapter == SIZE_MAX ? ESP_ERR_INVALID_ARG : book_epub_chapter_title(book, chapter, buf, cap);
    }
    size_t n = strlen(entry->title);
    if (n >= cap) return ESP_ERR_INVALID_SIZE;
    memcpy(buf, entry->title, n + 1);
    return ESP_OK;
}

const char *book_epub_navigation_anchor(book_epub_t *book, size_t position) {
    nav_entry_t *entry = navigation_entry(book, position);
    return entry && entry->anchor[0] ? entry->anchor : NULL;
}
size_t book_epub_navigation_source_offset(book_epub_t *book, size_t position) {
    nav_entry_t *entry = navigation_entry(book, position);
    return entry && entry->source_offset != UINT32_MAX ? entry->source_offset : SIZE_MAX;
}

esp_err_t book_epub_chapter_title(book_epub_t *book, size_t i, char *buf, size_t cap) {
    if (!book || i >= book->count || !buf || !cap) return ESP_ERR_INVALID_ARG;
    chapter_heading(book, i);
    buf[0] = 0; size_t n = strlen(book->chapters[i].title);
    if (n >= cap) return ESP_ERR_INVALID_SIZE;
    memcpy(buf, book->chapters[i].title, n + 1); return ESP_OK;
}

esp_err_t book_epub_reader_title(book_epub_t *book, size_t chapter, size_t navigation, char *buf, size_t cap) {
    if (!buf || !cap) return ESP_ERR_INVALID_ARG;
    buf[0] = 0;
    if (!book || chapter >= book->count) return ESP_ERR_INVALID_ARG;
    nav_entry_t *entry = navigation == SIZE_MAX ? NULL : navigation_entry(book, navigation);
    const char *title;
    if (entry && entry->chapter == chapter) {
        title = entry->title;
    } else {
        chapter_heading(book, chapter);
        if (!book->chapters[chapter].titled) return ESP_ERR_NOT_FOUND;
        title = book->chapters[chapter].title;
    }
    if (!title || !*title || front_matter_title(title) || !strcmp(title, "目录") ||
        !strcmp(title, "目次") || !strcasecmp(title, "Contents") ||
        !strcasecmp(title, "Table of Contents")) return ESP_ERR_NOT_FOUND;
    size_t n = strlen(title);
    if (n >= cap) return ESP_ERR_INVALID_SIZE;
    memcpy(buf, title, n + 1);
    return ESP_OK;
}
// 仅提取章节引用的本地样式，超过预算的 CSS 忽略但不阻断正文。
// Load bounded in-book stylesheets; oversized CSS never blocks chapter text.
static char *chapter_css(book_epub_t *book, const char *chapter_path,
                         const char *html, size_t len, size_t *css_len) {
    char *css = NULL; *css_len = 0;
    const char *at = html, *end = html + len;
    while (at < end) {
        const char *tag = at;
        while (tag + 5 <= end && strncasecmp(tag, "<link", 5)) ++tag;
        if (tag + 5 > end) break;
        const char *close = memchr(tag + 5, '>', (size_t)(end - tag - 5));
        if (!close) break;
        const char *attrs_end = close;
        while (attrs_end > tag + 5 && space(attrs_end[-1])) --attrs_end;
        if (attrs_end > tag + 5 && attrs_end[-1] == '/') --attrs_end;
        token_t t = {.attrs = {tag + 5, (size_t)(attrs_end - tag - 5)}};
        char rel[80], href[EPUB_PATH_CAP], type[80];
        if (attribute(t, "rel", rel, sizeof(rel)) && attribute(t, "href", href, sizeof(href)) &&
            attribute(t, "type", type, sizeof(type)) && href[0] &&
            (word(rel, "stylesheet") || !strcasecmp(type, "text/css"))) {
            char path[EPUB_PATH_CAP];
            if (resolve_path(chapter_path, href, path)) {
                int index = zip_find(book->zip, path);
                size_t n = index >= 0 ? zip_entry_size(book->zip, index) : 0;
                if (n && n <= EPUB_CSS_FILE_MAX && *css_len < EPUB_CSS_MAX &&
                    n < EPUB_CSS_MAX - *css_len) {
                    char *next = heap_caps_realloc(css, *css_len + n + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
                    if (next) {
                        css = next;
                        if (zip_extract(book->zip, index, css + *css_len, n) == ESP_OK) {
                            *css_len += n; css[(*css_len)++] = '\n';
                        }
                    }
                }
            }
        }
        at = close + 1;
    }
    return css;
}

typedef struct {
    book_epub_t *book;
    const char *chapter_path;
    unsigned remaining;
    int last_entry;
    bool last_small;
} note_image_probe_t;

static bool probe_note_image(void *ctx, const char *src, unsigned max_side) {
    note_image_probe_t *probe = ctx;
    char path[EPUB_PATH_CAP];
    if (!resolve_path(probe->chapter_path, src, path)) return false;
    int entry = zip_find(probe->book->zip, path);
    if (entry < 0) return false;
    if (entry == probe->last_entry) return probe->last_small;
    size_t bytes = zip_entry_size(probe->book->zip, entry);
    // Only inspect bounded small ZIP assets; the marker never uses an image decoder.
    if (!probe->remaining || !bytes || bytes > 16 * 1024 ||
        zip_entry_packed_size(probe->book->zip, entry) > 16 * 1024) return false;
    --probe->remaining;
    probe->last_entry = entry;
    probe->last_small = false;
    uint8_t *data = psram(bytes);
    if (!data) return false;
    unsigned width = 0, height = 0;
    if (zip_extract(probe->book->zip, entry, data, bytes) == ESP_OK) {
        if (book_png_frame(data, bytes, &width, &height) ||
            book_jpeg_frame(data, bytes, NULL, &width, &height, NULL)) {
            probe->last_small = width && height && width <= max_side && height <= max_side;
        }
    }
    free(data);
    return probe->last_small;
}

static bool load_manifest_html(book_epub_t *book) {
    if (book->manifest_html) return true;
    char opf[EPUB_PATH_CAP];
    if (container_path(book, opf) != ESP_OK) return false;
    char *text;
    size_t len;
    if (load_entry(book, zip_find(book->zip, opf), &text, &len) != ESP_OK) return false;
    uint8_t *entries = heap_caps_calloc((zip_entry_count(book->zip) + 7) / 8, 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!entries) { free(text); return false; }
    xml_t xml;
    xml_reader(&xml, text, len);
    token_t token;
    size_t depth = 0;
    while (xml_next(&xml, &token)) {
        if (token.kind == XML_OPEN && token.depth == 2 && local_name(token.name, "manifest")) depth = token.depth;
        if (token.kind == XML_CLOSE && token.depth == depth) break;
        if (!depth || token.kind != XML_OPEN || token.depth != depth + 1 || !local_name(token.name, "item")) continue;
        char type[80], href[EPUB_PATH_CAP], path[EPUB_PATH_CAP];
        if (!attribute(token, "media-type", type, sizeof(type)) ||
            (strcmp(type, "application/xhtml+xml") && strcmp(type, "text/html")) ||
            !attribute(token, "href", href, sizeof(href)) || !resolve_path(opf, href, path)) continue;
        int index = zip_find(book->zip, path);
        if (index >= 0) entries[index / 8] |= 1u << (index % 8);
    }
    free(text);
    if (xml.failed || !depth) { free(entries); return false; }
    book->manifest_html = entries;
    return true;
}

static int chapter_entry(book_epub_t *book, size_t chapter) {
    if (!book) return -1;
    if (chapter < book->count) return book->chapters[chapter].zip_index;
    if (chapter < EPUB_AUXILIARY_BASE) return -1;
    size_t index = chapter - EPUB_AUXILIARY_BASE;
    if (index >= zip_entry_count(book->zip) || !load_manifest_html(book)) return -1;
    return book->manifest_html[index / 8] & (1u << (index % 8)) ? (int)index : -1;
}

static bool has_page_target(const nav_entry_t *entry, size_t chapter) {
    return entry->chapter == chapter && entry->valid &&
           (entry->anchor[0] || entry->source_offset != UINT32_MAX) &&
           !front_matter_title(entry->title);
}

static html_toc_target_t *chapter_page_targets(const book_epub_t *book, size_t chapter, size_t *count) {
    *count = 0;
    for (size_t i = 0; i < book->authored_count; ++i)
        if (has_page_target(&book->navigation[i], chapter)) ++*count;
    if (!*count) return NULL;
    html_toc_target_t *targets = psram(*count * sizeof(*targets));
    if (!targets) { *count = 0; return NULL; }
    size_t next = 0;
    for (size_t i = 0; i < book->authored_count; ++i) {
        const nav_entry_t *entry = &book->navigation[i];
        if (!has_page_target(entry, chapter)) continue;
        targets[next++] = (html_toc_target_t){.anchor = entry->anchor,
            .source_offset = entry->source_offset == UINT32_MAX ? SIZE_MAX : entry->source_offset,
            .entry = (uint16_t)(i+1)};
    }
    return targets;
}

static void mark_toc_pages(html_text_t *text, const html_toc_target_t *targets, size_t count,
                           size_t *anchor_offset) {
    size_t destination = anchor_offset ? *anchor_offset : SIZE_MAX;
    for (size_t i = 0; i < count; ++i) {
        size_t offset = targets[i].text_offset;
        if (offset >= text->len) continue;
        size_t lo = 0, hi = text->count;
        while (lo < hi) {
            size_t mid = lo + (hi - lo) / 2;
            const blk_t *block = &text->blocks[mid];
            if (block->offset + block->len <= offset) lo = mid + 1;
            else hi = mid;
        }
        if (lo == text->count) continue;
        blk_t *block = &text->blocks[lo];
        block->page_break_before = true;
        block->toc_entry = targets[i].entry;
        if (destination == offset) *anchor_offset = block->offset;
    }
}

esp_err_t book_epub_load_target(book_epub_t *book, size_t i, const char *anchor,
                                size_t source_offset, size_t *anchor_offset, html_text_t *out) {
    if (!out) return ESP_ERR_INVALID_ARG;
    memset(out, 0, sizeof(*out));
    int entry = chapter_entry(book, i);
    if (entry < 0) return ESP_ERR_INVALID_ARG;
    char *text; size_t len; esp_err_t err = load_entry(book, entry, &text, &len);
    if (err != ESP_OK) return err;
    size_t css_len = 0;
    const char *path = zip_entry_name(book->zip, entry);
    char *css = chapter_css(book, path, text, len, &css_len);
    note_image_probe_t probe = {.book = book, .chapter_path = path, .remaining = 16, .last_entry = -1};
    size_t target_count = 0;
    html_toc_target_t *targets = chapter_page_targets(book, i, &target_count);
    err = html_to_blocks_with_toc(text, len, css, css_len, anchor, source_offset, anchor_offset,
                                probe_note_image, &probe, targets, target_count, out);
    if (err == ESP_OK) mark_toc_pages(out, targets, target_count, anchor_offset);
    free(targets);
    free(css); free(text); return err;
}
esp_err_t book_epub_load_anchor(book_epub_t *book, size_t i, const char *anchor,
                                size_t *anchor_offset, html_text_t *out) {
    return book_epub_load_target(book, i, anchor, SIZE_MAX, anchor_offset, out);
}
esp_err_t book_epub_load(book_epub_t *book, size_t i, html_text_t *out) {
    return book_epub_load_anchor(book, i, NULL, NULL, out);
}
bool book_epub_link_target(book_epub_t *book, size_t from, const char *href,
                          size_t *chapter, char *anchor, size_t capacity) {
    if (!href || !chapter || !anchor || capacity < 2)
        return false;
    const char *part = strchr(href, '#');
    if (part && !part[1]) return false;
    const int source = chapter_entry(book, from);
    if (source < 0) return false;
    char path[EPUB_PATH_CAP];
    if (!resolve_path(zip_entry_name(book->zip, source), href, path)) return false;
    int entry = zip_find(book->zip, path);
    if (entry < 0) return false;
    size_t target = from;
    if (entry != source) {
        for (target = 0; target < book->count && book->chapters[target].zip_index != entry; ++target) {}
        if (target == book->count) {
            if (!part) return false;
            // 临时引用使用 ZIP 条目编号，不追加到正文阅读顺序。/ Address auxiliary documents without adding them to the spine.
            target = EPUB_AUXILIARY_BASE + (size_t)entry;
            if (chapter_entry(book, target) < 0 || zip_entry_size(book->zip, entry) > EPUB_ENTRY_MAX) return false;
        }
    }
    size_t used = 0;
    if (part) ++part;
    while (part && *part) {
        int c = (unsigned char)*part;
        if (c == '%') {
            if (!part[1] || !part[2]) return false;
            int a = hex(part[1]), b = hex(part[2]);
            if (a < 0 || b < 0) return false;
            c = (a << 4) | b;
            part += 2;
        }
        if (c <= 32 || c == 127 || used + 1 >= capacity) return false;
        anchor[used++] = (char)c;
        ++part;
    }
    anchor[used] = 0;
    *chapter = target;
    return true;
}
static int epub_image_entry(book_epub_t *book, size_t chapter, const char *src, char path[EPUB_PATH_CAP]) {
    int chapter_zip = chapter_entry(book, chapter);
    if (chapter_zip < 0 || !src || !resolve_path(zip_entry_name(book->zip, chapter_zip), src, path)) return -2;
    return zip_find(book->zip, path);
}

esp_err_t book_epub_image_prefix(book_epub_t *book, size_t chapter, const char *src,
                                void *data, size_t capacity, size_t *size) {
    char path[EPUB_PATH_CAP];
    int entry = epub_image_entry(book, chapter, src, path);
    if (entry < 0) return entry == -1 ? ESP_ERR_NOT_FOUND : ESP_ERR_INVALID_ARG;
    return zip_extract_prefix(book->zip, entry, data, capacity, size);
}

esp_err_t book_epub_image(book_epub_t *book, size_t chapter, const char *src,
                          uint8_t **data, size_t *size, bool *png) {
    if (!data || !size || !png) return ESP_ERR_INVALID_ARG;
    *data = NULL; *size = 0; *png = false;
    char path[EPUB_PATH_CAP];
    int entry = epub_image_entry(book, chapter, src, path);
    if (entry < 0) return entry == -1 ? ESP_ERR_NOT_FOUND : ESP_ERR_INVALID_ARG;
    size_t n = zip_entry_size(book->zip, entry);
    if (!n || n > ZIP_OUTPUT_MAX) return ESP_ERR_INVALID_SIZE;
    uint8_t *image = psram(n);
    if (!image) return ESP_ERR_NO_MEM;
    esp_err_t err = zip_extract(book->zip, entry, image, n);
    if (err != ESP_OK) { free(image); return err; }
    bool is_png = n >= 8 && !memcmp(image, "\x89PNG\r\n\x1a\n", 8);
    bool is_jpeg = n >= 3 && image[0] == 0xff && image[1] == 0xd8 && image[2] == 0xff;
    if (!is_png && !is_jpeg && !book_gif_signature(image, n)) {
        // 部分 EPUB 用 SVG 包一张位图，只解析这一层引用。
        // Some EPUBs wrap one raster image in SVG. Resolve that one reference.
        char nested[EPUB_PATH_CAP] = {0};
        for (size_t i = 0; i + 4 < n && !nested[0]; ++i) {
            if (strncasecmp((const char *)image + i, "href", 4)) continue;
            size_t p = i + 4;
            while (p < n && (image[p] == ' ' || image[p] == '\t' || image[p] == '\r' || image[p] == '\n')) ++p;
            if (p >= n || image[p++] != '=') continue;
            while (p < n && (image[p] == ' ' || image[p] == '\t' || image[p] == '\r' || image[p] == '\n')) ++p;
            if (p >= n || (image[p] != '\'' && image[p] != '"')) continue;
            uint8_t quote = image[p++]; size_t start = p;
            while (p < n && image[p] != quote) ++p;
            size_t length = p - start;
            if (!length || length >= sizeof(nested)) continue;
            char href[EPUB_PATH_CAP] = {0};
            if (!decode((span_t){(const char *)image + start, length}, href, sizeof(href), false, false) ||
                !resolve_path(path, href, nested)) nested[0] = 0;
        }
        free(image); image = NULL;
        if (!nested[0]) return ESP_ERR_NOT_SUPPORTED;
        entry = zip_find(book->zip, nested);
        n = entry >= 0 ? zip_entry_size(book->zip, entry) : 0;
        if (entry < 0) return ESP_ERR_NOT_FOUND;
        if (!n || n > ZIP_OUTPUT_MAX) return ESP_ERR_INVALID_SIZE;
        image = psram(n);
        if (!image) return ESP_ERR_NO_MEM;
        err = zip_extract(book->zip, entry, image, n);
        if (err != ESP_OK) { free(image); return err; }
        is_png = n >= 8 && !memcmp(image, "\x89PNG\r\n\x1a\n", 8);
        is_jpeg = n >= 3 && image[0] == 0xff && image[1] == 0xd8 && image[2] == 0xff;
        if (!is_png && !is_jpeg && !book_gif_signature(image, n)) { free(image); return ESP_ERR_NOT_SUPPORTED; }
    }
    *data = image; *size = n; *png = is_png;
    return ESP_OK;
}
uint32_t book_epub_total_bytes(const book_epub_t *book) { return book ? book->total : 0; }
uint32_t book_epub_chapter_byte_offset(const book_epub_t *book, size_t i) { return book && i < book->count ? book->chapters[i].offset : 0; }

static void copy_metadata_field(char *out, size_t cap, const char *field) {
    size_t len = strlen(field);
    if (len >= cap) {
        len = cap - 1;
        while (len && ((unsigned char)field[len] & 0xc0) == 0x80) --len;
    }
    while (len && field[len - 1] == ' ') --len;
    memcpy(out, field, len);
    out[len] = 0;
}

static uint32_t metadata_checksum(const epub_meta_cache_payload_t *payload) {
    return (uint32_t)crc32(0, (const Bytef *)payload, offsetof(epub_meta_cache_payload_t, checksum));
}

static const char *const title_brackets[][2] = {{"(", ")"}, {"（", "）"}, {"【", "】"}, {"[", "]"}};

static char *title_group_start(char *title, char *end, const char *open, const char *close) {
    const size_t open_len = strlen(open), close_len = strlen(close);
    if ((size_t)(end-title) <= close_len || strncmp(end-close_len,close,close_len)) return NULL;
    unsigned depth = 1;
    for (char *p = end-close_len; p > title;) {
        --p;
        if (!strncmp(p,close,close_len)) ++depth;
        else if (!strncmp(p,open,open_len) && !--depth) return p;
    }
    return NULL;
}

static bool title_blurb(const char *text, size_t len) {
    return len >= 54 && (strstr(text,"。") || strstr(text,"！") || strstr(text,"？") ||
                         strchr(text,'!') || strstr(text,"亲自作序") || strstr(text,"重磅") ||
                         strstr(text,"推荐") || strstr(text,"畅销榜"));
}

static bool title_imprint(const char *start, const char *end) {
    static const char *const endings[] = {"出品", "文库", "系列", "丛书"};
    for (size_t i = 0; i < sizeof(endings)/sizeof(endings[0]); ++i) {
        size_t len = strlen(endings[i]);
        if ((size_t)(end-start) >= len && !memcmp(end-len,endings[i],len)) return true;
    }
    return false;
}

static const char *skip_title_separators(const char *p, const char *end) {
    while (p < end) {
        if (space(*p) || *p == ':') ++p;
        else if (end-p >= (ptrdiff_t)strlen("：") && !memcmp(p,"：",strlen("："))) p += strlen("：");
        else break;
    }
    return p;
}

static bool title_matches_filename(const char *title, const char *path) {
    const char *stem = strrchr(path,'/');
    stem = stem ? stem+1 : path;
    const char *stem_end = strrchr(stem,'.');
    if (!stem_end || stem_end == stem) stem_end = stem+strlen(stem);
    const char *title_end = title+strlen(title);
    for (;;) {
        title = skip_title_separators(title,title_end);
        stem = skip_title_separators(stem,stem_end);
        if (title == title_end || stem == stem_end) return title == title_end && stem == stem_end;
        if (*title++ != *stem++) return false;
    }
}

static void clean_metadata_title(const char *path, char *title) {
    char *end = title+strlen(title);
    while (end > title && end[-1] == ' ') *--end = 0;
    bool removed = false;
    for (;;) {
        char *suffix = NULL;
        for (size_t i = 0; i < sizeof(title_brackets)/sizeof(title_brackets[0]); ++i) {
            const char *open = title_brackets[i][0], *close = title_brackets[i][1];
            char *start = title_group_start(title,end,open,close);
            if (start && start > title &&
                (title_blurb(start,(size_t)(end-start)) ||
                 title_imprint(start+strlen(open),end-strlen(close)))) suffix = start;
        }
        if (!suffix) break;
        while (suffix > title && suffix[-1] == ' ') --suffix;
        *suffix = 0;
        end = suffix;
        removed = true;
    }
    // Publisher labels can obscure the main title. Let the user's filename decide.
    static const char publisher_prefix[] = "作家榜经典：";
    if (!strncmp(title,publisher_prefix,sizeof(publisher_prefix)-1)) {
        title[0] = 0;
        return;
    }
    // A leftover prose block has no reliable trailing boundary, including a clipped title.
    for (size_t i = 0; i < sizeof(title_brackets)/sizeof(title_brackets[0]); ++i) {
        const char *suffix = strstr(title,title_brackets[i][0]);
        if (suffix && suffix > title && title_blurb(suffix,strlen(suffix))) {
            title[0] = 0;
            return;
        }
    }
    if (removed && title_matches_filename(title,path)) title[0] = 0;
}

esp_err_t book_epub_metadata_cached(const char *path, char *title, size_t title_cap,
                                    char *author, size_t author_cap) {
    if (!path || !title || !title_cap || !author || !author_cap) return ESP_ERR_INVALID_ARG;
    title[0] = author[0] = 0;
    char cache_path[112]; book_index_cache_header_t cache_key;
    bool cacheable = book_index_cache_prepare(path, EPUB_META_CACHE_TAG, EPUB_META_CACHE_VERSION,
                                              cache_path, sizeof(cache_path), &cache_key);
    if (cacheable) {
        FILE* cache = book_index_cache_open_persistent_read(cache_path, &cache_key);
        if (cache) {
            epub_meta_cache_payload_t payload;
            bool ok = fread(&payload, 1, sizeof(payload), cache) == sizeof(payload) &&
                fgetc(cache) == EOF && memchr(payload.title, 0, sizeof(payload.title)) &&
                memchr(payload.author, 0, sizeof(payload.author)) &&
                payload.checksum == metadata_checksum(&payload);
            fclose(cache);
            if (ok) {
                copy_metadata_field(title, title_cap, payload.title);
                copy_metadata_field(author, author_cap, payload.author);
                return ESP_OK;
            }
        }
    }
    return ESP_ERR_NOT_FOUND;
}

// 首页/书架封面入口使用受检 PSRAM 工作区，不能在嵌套 ZIP 调用上叠加大块栈数组。
// Home/shelf artwork uses checked PSRAM scratch instead of stacking large arrays above nested ZIP calls.
typedef struct {
    char opf[EPUB_PATH_CAP];
    xml_t xml;
    epub_meta_cache_payload_t payload;
} metadata_scratch_t;
typedef struct {
    char opf[EPUB_PATH_CAP], cover_path[EPUB_PATH_CAP], href[EPUB_PATH_CAP], page_path[EPUB_PATH_CAP];
    char cover_id[EPUB_ID_CAP], id[EPUB_ID_CAP], media[80], props[256], name[64], content[EPUB_ID_CAP];
    xml_t xml;
} cover_scratch_t;

static bool cover_raster_path(const char *path, bool *png) {
    const char *ext = strrchr(path, '.');
    if (!ext) return false;
    *png = !strcasecmp(ext, ".png");
    return *png || !strcasecmp(ext, ".jpg") || !strcasecmp(ext, ".jpeg");
}

static esp_err_t cover_from_guide(book_epub_t *book, cover_scratch_t *s,
                                  const char *opf, size_t opf_len, bool *png) {
    size_t guide_depth = 0;
    int page = -1;
    token_t t;
    xml_reader(&s->xml, opf, opf_len);
    while (xml_next(&s->xml, &t)) {
        if (t.kind == XML_OPEN && !t.empty && t.depth == 2 && local_name(t.name, "guide"))
            guide_depth = t.depth;
        if (!guide_depth) continue;
        if (t.kind == XML_CLOSE && t.depth == guide_depth) break;
        if (t.kind == XML_OPEN && t.depth == guide_depth + 1 && local_name(t.name, "reference") &&
            attribute(t, "type", s->name, sizeof(s->name)) && !strcmp(s->name, "cover") &&
            attribute(t, "href", s->href, sizeof(s->href)) &&
            resolve_path(s->opf, s->href, s->page_path)) {
            page = zip_find(book->zip, s->page_path);
            if (page >= 0) break;
        }
    }
    if (page < 0) return ESP_ERR_NOT_FOUND;
    if (cover_raster_path(s->page_path, png)) {
        strcpy(s->cover_path, s->page_path);
        return ESP_OK;
    }
    // 只读 guide 明确指定的封面页，避免把正文插图当成封面。
    // Read only the explicitly designated cover page, so body illustrations are not used as covers.
    if (zip_entry_size(book->zip, page) > EPUB_COVER_PAGE_MAX) return ESP_ERR_INVALID_SIZE;
    char *html;
    size_t len;
    esp_err_t err = load_entry(book, page, &html, &len);
    if (err != ESP_OK) return err;
    err = ESP_ERR_NOT_FOUND;
    xml_reader(&s->xml, html, len);
    while (xml_next(&s->xml, &t)) {
        if (t.kind != XML_OPEN) continue;
        if (local_name(t.name, "img")) {
            if (!attribute(t, "src", s->href, sizeof(s->href))) continue;
        } else if (local_name(t.name, "image")) {
            if (!attribute(t, "href", s->href, sizeof(s->href))) continue;
            if (!s->href[0] && !attribute(t, "xlink:href", s->href, sizeof(s->href))) continue;
        } else continue;
        if (s->href[0] && resolve_path(s->page_path, s->href, s->cover_path) &&
            cover_raster_path(s->cover_path, png) && zip_find(book->zip, s->cover_path) >= 0) {
            err = ESP_OK;
            break;
        }
    }
    free(html);
    return err;
}

esp_err_t book_epub_metadata(const char *path, char *title, size_t title_cap, char *author, size_t author_cap) {
    if (!path || !title || !title_cap || !author || !author_cap) return ESP_ERR_INVALID_ARG;
    if (book_epub_metadata_cached(path, title, title_cap, author, author_cap) == ESP_OK) return ESP_OK;
    char cache_path[112]; book_index_cache_header_t cache_key;
    bool cacheable = book_index_cache_prepare(path, EPUB_META_CACHE_TAG, EPUB_META_CACHE_VERSION,
                                              cache_path, sizeof(cache_path), &cache_key);
    book_epub_t *book = psram(sizeof(*book));
    if (!book) return ESP_ERR_NO_MEM;
    metadata_scratch_t *scratch = psram(sizeof(*scratch));
    if (!scratch) { free(book); return ESP_ERR_NO_MEM; }
    memset(scratch, 0, sizeof(*scratch));
    memset(book, 0, sizeof(*book));
    esp_err_t err = zip_open(path, &book->zip);

    if (err == ESP_OK) err = container_path(book, scratch->opf);
    char *text = NULL; size_t len = 0;
    if (err == ESP_OK) err = load_entry(book, zip_find(book->zip, scratch->opf), &text, &len);
    if (err == ESP_OK) {
        token_t t; xml_reader(&scratch->xml, text, len);
        bool package = false, metadata = false;
        char *field = NULL;
        size_t field_cap = 0;
        epub_meta_cache_payload_t *payload = &scratch->payload;
        while (xml_next(&scratch->xml, &t)) {
            if (t.kind == XML_OPEN && t.depth == 1) package = local_name(t.name, "package");
            if (t.depth == 2 && t.kind != XML_TEXT && local_name(t.name, "metadata")) {
                if (t.kind == XML_CLOSE) break;
                metadata = !t.empty;
            }
            if (!package || !metadata || t.depth != 3) continue;
            if (t.kind == XML_OPEN && !t.empty) {
                if (!payload->title[0] && local_name(t.name, "title")) {
                    field = payload->title;
                    field_cap = sizeof(payload->title);
                } else if (!payload->author[0] && local_name(t.name, "creator")) {
                    field = payload->author;
                    field_cap = sizeof(payload->author);
                }
            } else if (t.kind == XML_TEXT && field && !decode(t.text, field, field_cap, true, t.cdata)) {
                field[0] = 0;
                field = NULL;
            } else if (t.kind == XML_CLOSE) {
                field = NULL;
            }
        }
        if (!package || scratch->xml.failed) err = ESP_ERR_INVALID_RESPONSE;
        else {
            clean_metadata_title(path,payload->title);
            copy_metadata_field(title, title_cap, payload->title);
            copy_metadata_field(author, author_cap, payload->author);
            if (cacheable && cache_key.media_epoch != book_index_cache_file_epoch(cache_key.source_size,cache_key.modified))
                cacheable = false;
            if (cacheable) {
                payload->checksum = metadata_checksum(payload);
                char temp[120];
                FILE* cache = book_index_cache_open_write(cache_path, &cache_key, temp, sizeof(temp));
                if (cache) {
                    bool ok = fwrite(payload, 1, sizeof(*payload), cache) == sizeof(*payload);
                    (void)book_index_cache_finish_write(cache, temp, cache_path, ok);
                }
            }
        }
    }
    free(scratch); free(text); book_epub_close(book);
    return err;
}

void book_epub_metadata_forget(const char *path) {
    const char *ext = path ? strrchr(path, '.') : NULL;
    if (!ext || strcasecmp(ext, ".epub")) return;
    char cache[112];
    book_index_cache_header_t key;
    if (book_index_cache_prepare(path, EPUB_META_CACHE_TAG, EPUB_META_CACHE_VERSION,
                                 cache, sizeof(cache), &key))
        book_index_cache_invalidate_file(key.source_size,key.modified);
    book_index_cache_remove(path, EPUB_META_CACHE_TAG);
}

enum { METADATA_JOBS = 24, METADATA_IDLE_MS = 180 };
typedef struct {
    uint32_t media;
    char path[BOOK_STORE_PATH_MAX];
} metadata_job_t;
static metadata_job_t *s_metadata_jobs;
static unsigned s_metadata_job_count;
static pthread_mutex_t s_metadata_mutex = PTHREAD_MUTEX_INITIALIZER;

void book_epub_metadata_schedule(const char *path, uint32_t media) {
    if (!path || strncmp(path, "/sdcard/", 8) || strlen(path) >= BOOK_STORE_PATH_MAX) return;
    const char *ext = strrchr(path, '.');
    if (!ext || strcasecmp(ext, ".epub")) return;
    pthread_mutex_lock(&s_metadata_mutex);
    if (!s_metadata_jobs) s_metadata_jobs = psram(METADATA_JOBS * sizeof(*s_metadata_jobs));
    if (s_metadata_jobs && s_metadata_job_count < METADATA_JOBS) {
        unsigned i = 0;
        while (i < s_metadata_job_count &&
               (s_metadata_jobs[i].media != media || strcmp(s_metadata_jobs[i].path,path))) ++i;
        if (i == s_metadata_job_count) {
            s_metadata_jobs[i].media = media;
            strcpy(s_metadata_jobs[i].path,path);
            ++s_metadata_job_count;
        }
    }
    pthread_mutex_unlock(&s_metadata_mutex);
}

bool book_epub_metadata_warm_tick(int64_t now_ms, uint32_t media) {
    static int64_t next;
    if (now_ms < next) return false;
    next = now_ms + METADATA_IDLE_MS;
    metadata_job_t job = {0};
    pthread_mutex_lock(&s_metadata_mutex);
    unsigned i = 0;
    while (i < s_metadata_job_count && s_metadata_jobs[i].media != media) ++i;
    if (i < s_metadata_job_count) job = s_metadata_jobs[i++];
    if (i) {
        s_metadata_job_count -= i;
        memmove(s_metadata_jobs,s_metadata_jobs+i,s_metadata_job_count*sizeof(*s_metadata_jobs));
    }
    pthread_mutex_unlock(&s_metadata_mutex);
    if (!job.path[0]) return false;
    char title[1], author[1];
    if (book_epub_metadata_cached(job.path,title,sizeof(title),author,sizeof(author)) == ESP_OK) return false;
    (void)book_epub_metadata(job.path,title,sizeof(title),author,sizeof(author));
    return true;
}

esp_err_t book_epub_cover(const char *path, uint8_t **data, size_t *size, bool *is_png) {
    if (!path || !data || !size || !is_png) return ESP_ERR_INVALID_ARG;
    *data = NULL; *size = 0; *is_png = false;
    book_epub_t *book = psram(sizeof(*book));
    if (!book) return ESP_ERR_NO_MEM;
    cover_scratch_t *scratch = psram(sizeof(*scratch));
    if (!scratch) { free(book); return ESP_ERR_NO_MEM; }
    memset(scratch, 0, sizeof(*scratch));
    memset(book, 0, sizeof(*book));
    esp_err_t err = zip_open(path, &book->zip);

    if (err == ESP_OK) err = container_path(book, scratch->opf);
    char *xml_text = NULL; size_t xml_len = 0;
    if (err == ESP_OK) err = load_entry(book, zip_find(book->zip, scratch->opf), &xml_text, &xml_len);
    if (err == ESP_OK) {

        bool cover_png = false;
        int index = -1;
        token_t t; xml_reader(&scratch->xml, xml_text, xml_len);
        while (xml_next(&scratch->xml, &t)) {
            if (t.kind == XML_OPEN && local_name(t.name, "meta")) {

                if (attribute(t, "name", scratch->name, sizeof(scratch->name)) && attribute(t, "content", scratch->content, sizeof(scratch->content)) && !strcmp(scratch->name, "cover"))
                    snprintf(scratch->cover_id, sizeof(scratch->cover_id), "%s", scratch->content);
            }
        }
        if (!scratch->xml.failed) {
            xml_reader(&scratch->xml, xml_text, xml_len);
            while (xml_next(&scratch->xml, &t)) {
                if (t.kind != XML_OPEN || !local_name(t.name, "item")) continue;

                if (!attribute(t, "id", scratch->id, sizeof(scratch->id)) || !attribute(t, "href", scratch->href, sizeof(scratch->href)) ||
                    !attribute(t, "media-type", scratch->media, sizeof(scratch->media)) || !attribute(t, "properties", scratch->props, sizeof(scratch->props))) continue;
                bool png = !strcmp(scratch->media, "image/png"), jpeg = !strcmp(scratch->media, "image/jpeg") || !strcmp(scratch->media, "image/jpg");
                if (!(png || jpeg) || !(word(scratch->props, "cover-image") || (scratch->cover_id[0] && !strcmp(scratch->id, scratch->cover_id)))) continue;
                if (resolve_path(scratch->opf, scratch->href, scratch->cover_path)) {
                    index = zip_find(book->zip, scratch->cover_path);
                    if (index >= 0) { cover_png = png; break; }
                }
            }
        }
        if (index < 0) {
            err = cover_from_guide(book, scratch, xml_text, xml_len, &cover_png);
            if (err == ESP_OK) index = zip_find(book->zip, scratch->cover_path);
        }
        if (err == ESP_OK) {
            size_t bytes = zip_entry_size(book->zip, index);
            if (index < 0) err = ESP_ERR_NOT_FOUND;
            else if (!bytes || bytes > ZIP_OUTPUT_MAX) err = ESP_ERR_INVALID_SIZE;
            else {
                uint8_t *image = psram(bytes);
                if (!image) err = ESP_ERR_NO_MEM;
                else {
                    err = zip_extract(book->zip, index, image, bytes);
                    if (err == ESP_OK) { *data = image; *size = bytes; *is_png = cover_png; }
                    else free(image);
                }
            }
        }
    }
    free(scratch); free(xml_text); book_epub_close(book); return err;
}
