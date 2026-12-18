/* SPDX-License-Identifier: Apache-2.0
 * 中文：TF 卡上的可读 Markdown 摘录和原文位置校验。
 * English: Readable Markdown excerpts on TF and verified source positions.
 */
#include "book_excerpts.h"
#include "markdown_text.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define PATH_CAP 288
#define LINE_CAP (2 * BOOK_EXCERPT_TEXT_MAX + 16)
#define HEADING_CAP (sizeof(((book_excerpt_t *)0)->label) + 8)
#define SOURCE_PREFIX BOOK_EXCERPT_SOURCE_MARK
#define RECORD_PREFIX BOOK_EXCERPT_RECORD_MARK
#define NAME_PREFIX "摘录·"
#define BACKUP_SUFFIX ".if-excerpt-old"
#define STAGE_SUFFIX ".if-excerpt-new"
#define PIN_ROOT BOOK_EXCERPTS_ROOT "/.pins"
#define ARCHIVE_MISSING 0
#define ARCHIVE_OWNED 1
#define ARCHIVE_OTHER 2

static bool suffix(const char *name, const char *ending) {
    size_t length = strlen(name), extra = strlen(ending);
    return length >= extra && !strcasecmp(name + length - extra, ending);
}

static bool excerpt_document_path(const char *path) {
    if (!book_excerpt_path(path) || strlen(path) >= PATH_CAP) return false;
    const char *name = path + sizeof(BOOK_EXCERPTS_ROOT);
    return name[0] != '.' && !strpbrk(name, "/\\") && suffix(name, ".md");
}

static bool remove_if_present(const char *path) {
    return !remove(path) || errno == ENOENT;
}

static void pin_path(const char *path, char *pin, size_t capacity) {
    snprintf(pin, capacity, PIN_ROOT "/%s", path + sizeof(BOOK_EXCERPTS_ROOT));
}

static bool clear_pin(const char *path) {
    char pin[PATH_CAP + sizeof(PIN_ROOT)];
    pin_path(path, pin, sizeof(pin));
    return remove_if_present(pin);
}

static bool document_pinned(const char *path) {
    char pin[PATH_CAP + sizeof(PIN_ROOT)];
    pin_path(path, pin, sizeof(pin));
    struct stat st;
    return !stat(pin, &st) && S_ISREG(st.st_mode);
}

esp_err_t book_excerpt_document_set_pinned(const char *path, bool pinned) {
    struct stat st;
    if (!excerpt_document_path(path)) return ESP_ERR_INVALID_ARG;
    if (stat(path, &st) || !S_ISREG(st.st_mode)) return ESP_FAIL;
    if (!pinned) return clear_pin(path) ? ESP_OK : ESP_FAIL;
    if (mkdir(PIN_ROOT, 0775) && errno != EEXIST) return ESP_FAIL;
    char pin[PATH_CAP + sizeof(PIN_ROOT)];
    pin_path(path, pin, sizeof(pin));
    FILE *file = fopen(pin, "ab");
    if (!file) return ESP_FAIL;
    return fclose(file) ? ESP_FAIL : ESP_OK;
}

esp_err_t book_excerpt_document_delete(const char *path) {
    struct stat st;
    if (!excerpt_document_path(path)) return ESP_ERR_INVALID_ARG;
    if (stat(path, &st) || !S_ISREG(st.st_mode)) return ESP_FAIL;
    char stage[PATH_CAP + sizeof(STAGE_SUFFIX)], backup[PATH_CAP + sizeof(BACKUP_SUFFIX)];
    snprintf(stage, sizeof(stage), "%s" STAGE_SUFFIX, path);
    snprintf(backup, sizeof(backup), "%s" BACKUP_SUFFIX, path);
    if (!remove_if_present(stage) || !remove_if_present(backup) || remove(path)) return ESP_FAIL;
    (void)clear_pin(path);
    return ESP_OK;
}

static bool recover(const char *path) {
    char backup[PATH_CAP + sizeof(BACKUP_SUFFIX)];
    snprintf(backup, sizeof(backup), "%s" BACKUP_SUFFIX, path);
    struct stat st;
    if (!stat(path, &st)) return S_ISREG(st.st_mode);
    if (errno != ENOENT) return false;
    if (stat(backup, &st)) return errno == ENOENT;
    if (!S_ISREG(st.st_mode)) return false;
    FILE *file = fopen(backup, "rb");
    if (!file) return false;
    char prefix[sizeof(SOURCE_PREFIX)-1];
    bool managed = fread(prefix,1,sizeof(prefix),file) == sizeof(prefix) &&
                   !memcmp(prefix,SOURCE_PREFIX,sizeof(prefix));
    fclose(file);
    return managed && rename(backup, path) == 0;
}

static int ownership(const char *path, const char *source) {
    if (!recover(path)) return -1;
    FILE *file = fopen(path, "rb");
    if (!file) return errno == ENOENT ? ARCHIVE_MISSING : -1;
    char line[sizeof(SOURCE_PREFIX) + PATH_CAP * 2 + 8];
    bool header = fgets(line, sizeof(line), file) && !strncmp(line, SOURCE_PREFIX, sizeof(SOURCE_PREFIX) - 1);
    bool error = ferror(file);
    fclose(file);
    if (error) return -1;
    if (!header) return ARCHIVE_OTHER;
    const char *encoded = line + sizeof(SOURCE_PREFIX) - 1;
    const char hex[] = "0123456789abcdef";
    for (const unsigned char *p = (const unsigned char *)source; *p; ++p, encoded += 2)
        if (encoded[0] != hex[*p >> 4] || encoded[1] != hex[*p & 15]) return ARCHIVE_OTHER;
    return !strncmp(encoded, " -->", 4) ? ARCHIVE_OWNED : ARCHIVE_OTHER;
}

bool book_excerpt_original_path(const char *archive, char *out, size_t capacity) {
    if (!out || !capacity || !excerpt_document_path(archive)) return false;
    FILE *file = fopen(archive,"rb");
    if (!file) return false;
    char line[sizeof(SOURCE_PREFIX)+PATH_CAP*2+8];
    bool read = fgets(line,sizeof(line),file) && !strncmp(line,SOURCE_PREFIX,sizeof(SOURCE_PREFIX)-1);
    fclose(file);
    if (!read) return false;
    const char *hex = "0123456789abcdef";
    const char *at = line+sizeof(SOURCE_PREFIX)-1;
    size_t n = 0;
    while (at[0] && at[0] != ' ') {
        if (!at[1] || n+1 >= capacity) return false;
        const char *hi = strchr(hex,at[0]), *lo = strchr(hex,at[1]);
        if (!hi || !lo) return false;
        unsigned byte = ((unsigned)(hi-hex)<<4) | (unsigned)(lo-hex);
        if (byte < 32) return false;
        out[n++] = (char)byte;
        at += 2;
    }
    out[n] = 0;
    return n && !strncmp(at," -->",4);
}

static esp_err_t archive_path(const char *source, char path[PATH_CAP], bool *exists) {
    if (!source || !*source || strlen(source) >= PATH_CAP || book_excerpt_path(source))
        return ESP_ERR_INVALID_ARG;
    const char *name = strrchr(source, '/');
    name = name ? name + 1 : source;
    const char *dot = strrchr(name, '.');
    size_t length = dot && dot != name ? (size_t)(dot - name) : strlen(name);
    if (length > 128) {
        length = 128;
        while (length && ((unsigned char)name[length] & 0xc0) == 0x80) --length;
    }
    char stem[129];
    for (size_t i = 0; i < length; ++i)
        stem[i] = (unsigned char)name[i] < 32 || strchr("<>:\"/\\|?*", name[i]) ? '_' : name[i];
    while (length && (stem[length - 1] == '.' || stem[length - 1] == ' ')) --length;
    if (!length) { memcpy(stem, "Excerpt", 7); length = 7; }
    stem[length] = 0;
    if (stem[0] == '.') stem[0] = '_';
    uint32_t hash = UINT32_C(2166136261);
    for (const unsigned char *p = (const unsigned char *)source; *p; ++p)
        hash = (hash ^ *p) * UINT32_C(16777619);
    char vacant[PATH_CAP] = "";
    for (unsigned attempt = 0; attempt < 16; ++attempt) {
        if (!attempt) snprintf(path, PATH_CAP, BOOK_EXCERPTS_ROOT "/" NAME_PREFIX "%s.md", stem);
        else if (attempt == 1) snprintf(path, PATH_CAP, BOOK_EXCERPTS_ROOT "/" NAME_PREFIX "%s-%08lx.md", stem,
                                        (unsigned long)hash);
        else snprintf(path, PATH_CAP, BOOK_EXCERPTS_ROOT "/" NAME_PREFIX "%s-%08lx-%u.md", stem,
                      (unsigned long)hash, attempt);
        int status = ownership(path, source);
        if (status < 0) return ESP_FAIL;
        if (status == ARCHIVE_OWNED) { *exists = true; return ESP_OK; }
        if (status == ARCHIVE_MISSING) {
            if (!vacant[0]) strcpy(vacant, path);

        }
    }
    if (!vacant[0]) return ESP_ERR_INVALID_STATE;
    strcpy(path, vacant);
    *exists = false;
    return ESP_OK;
}

static bool punctuation(unsigned char c) {
    return c && c < 128 && ispunct(c);
}

static bool excerpt_date_valid(const char *text, size_t length) {
    if (length != 10) return false;
    for (size_t i=0; i<length; ++i) {
        if (i == 4 || i == 7) {
            if (text[i] != '-') return false;
        } else if (!isdigit((unsigned char)text[i])) return false;
    }
    return true;
}

static bool excerpt_has_text(const char *text) {
    while (*text) {
        if (isspace((unsigned char)*text)) ++text;
        else if (!strncmp(text,"\xe3\x80\x80",3) || !strncmp(text,"\xe2\x80\x8b",3) ||
                 !strncmp(text,"\xef\xbb\xbf",3)) text += 3;
        else if (!strncmp(text,"\xc2\xa0",2)) text += 2;
        else return true;
    }
    return false;
}

static bool read_entry(FILE *file, const char *marker, book_excerpt_t *entry, char *heading, char *quote) {
    unsigned long off, context;
    int used = 0;
    const char *fields = marker + sizeof(RECORD_PREFIX) - 1;
    if (sscanf(fields,"%u %lu %lx %n",&entry->chapter,&off,&context,&used) != 3 || !used)
        return false;
    entry->offset = off;
    entry->context = (uint32_t)context;
    fields += used;
    entry->ordinal = 0;
    entry->date[0] = 0;
    if (strncmp(fields,"-->",3)) {
        unsigned long section_offset;
        used = 0;
        if (sscanf(fields,"%u %lu %u %n",&entry->section_chapter,&section_offset,&entry->ordinal,&used) != 3 ||
            !used || !entry->ordinal || strncmp(fields+used,"-->",3)) return false;
        entry->section_offset = section_offset;
    }
    if (!fgets(heading,HEADING_CAP,file) || !strchr(heading,'\n')) return false;
    const char *label = heading;
    while (*label == '#') ++label;
    if (label == heading || *label++ != ' ') return false;
    size_t label_len = strcspn(label,"\r\n");
    if (label_len >= sizeof(entry->label)) return false;
    memcpy(entry->label,label,label_len);
    entry->label[label_len] = 0;
    if (!fgets(quote,LINE_CAP,file)) return false;
    if (entry->ordinal && strncmp(quote,"> ",2)) {
        size_t length = strcspn(quote,"\r\n");
        if (!excerpt_date_valid(quote,length)) return false;
        memcpy(entry->date,quote,length);
        entry->date[length] = 0;
        if (!fgets(quote,LINE_CAP,file) || strspn(quote,"\r\n") != strlen(quote) ||
            !fgets(quote,LINE_CAP,file)) return false;
    }
    if (strncmp(quote,"> ",2) || !strchr(quote,'\n')) return false;
    size_t size = 0;
    for (const char *p = quote + 2; *p && *p != '\r' && *p != '\n'; ++p) {
        if (size == BOOK_EXCERPT_TEXT_MAX) return false;
        if (*p == '\\' && punctuation((unsigned char)p[1])) ++p;
        entry->text[size++] = *p;
    }
    entry->text[size] = 0;
    return excerpt_has_text(entry->text);
}

static bool quote_matches(const char *source, const char *quote, size_t n) {
    for (size_t i = 0; i < n; ++i) {
        char c = source[i];
        if (c == '\r' || c == '\n') c = ' ';
        if (c != quote[i]) return false;
    }
    return true;
}

static bool same_entry(const book_excerpt_t *stored, const book_excerpt_t *entry) {
    size_t n = strlen(stored->text);
    return stored->chapter == entry->chapter && stored->offset == entry->offset &&
        stored->context == entry->context && n == strlen(entry->text) &&
        quote_matches(entry->text,stored->text,n);
}

static bool same_archive_record(const book_excerpt_t *stored, const book_excerpt_t *expected) {
    return same_entry(stored,expected) && !strcmp(stored->label,expected->label) &&
        !strcmp(stored->date,expected->date) && stored->ordinal == expected->ordinal &&
        (!stored->ordinal || (stored->section_chapter == expected->section_chapter &&
                              stored->section_offset == expected->section_offset));
}

typedef struct {
    size_t chapter, length, count, capacity;
    const char *text;
    book_text_range_t *ranges;
    book_excerpt_t *hit_entry;
    size_t hit, hit_index, hit_bytes;
} chapter_ranges_t;

static bool entry_at_saved_position(const char *text, size_t length, const book_excerpt_t *entry, size_t bytes) {
    return text && bytes && bytes <= length && entry->offset <= length-bytes &&
        quote_matches(text+entry->offset,entry->text,bytes) &&
        book_excerpt_context(text,length,entry->offset,entry->offset+bytes) == entry->context;
}

static bool collect_range(chapter_ranges_t *chapter, const book_excerpt_t *entry, size_t index) {
    if (entry->chapter != chapter->chapter) return true;
    size_t size = strlen(entry->text);
    // 自动标记只使用已核实的保存偏移；手动跳转才尝试重新定位。/ Verify saved offsets for passive marks; only explicit jumps search for relocated text.
    if (!entry_at_saved_position(chapter->text,chapter->length,entry,size)) return true;
    if (chapter->hit_entry) {
        if (chapter->hit >= entry->offset && chapter->hit-entry->offset < size &&
            (!chapter->hit_bytes || size < chapter->hit_bytes)) {
            *chapter->hit_entry = *entry;
            chapter->hit_index = index;
            chapter->hit_bytes = size;
        }
        return true;
    }
    if (chapter->count == chapter->capacity) {
        size_t capacity = chapter->capacity ? chapter->capacity*2 : 8;
        book_text_range_t *grown = realloc(chapter->ranges,capacity*sizeof(*grown));
        if (!grown) return false;
        chapter->ranges = grown;
        chapter->capacity = capacity;
    }
    chapter->ranges[chapter->count++] = (book_text_range_t){entry->offset,entry->offset+size};
    return true;
}

typedef struct { unsigned chapter, count; uint32_t label_hash; } legacy_excerpt_group_t;

typedef struct {
    html_text_t *text;
    size_t byte_capacity, block_capacity;
    legacy_excerpt_group_t *groups;
    size_t group_count, group_capacity;
} excerpt_render_t;

typedef struct { unsigned modern_max, legacy_count; } excerpt_numbering_t;
typedef enum { EXCERPT_APPEND, EXCERPT_REPLACE, EXCERPT_DELETE } excerpt_operation_t;
typedef struct {
    long start, end;
    size_t offset;
    unsigned chapter;
} excerpt_span_t;
typedef struct {
    excerpt_operation_t operation;
    const book_excerpt_t *expected, *replacement;
    size_t index;
    bool matched;
    excerpt_span_t *spans;
    size_t count, capacity;
    long input_end, matched_start, matched_body_end, matched_heading, matched_quote;
    excerpt_numbering_t numbering;
} excerpt_change_t;

// Old and new archives keep the same editable Markdown record format on TF.
static const char *excerpt_label(const char *label, char date[11]) {
    date[0] = 0;
    size_t length = strlen(label);
    if (length < 10 || !excerpt_date_valid(label,10)) return label;
    static const char separator[] = " · ";
    if (length != 10 && strncmp(label+10,separator,sizeof(separator)-1)) return label;
    memcpy(date,label,10);
    date[10] = 0;
    return length == 10 ? label+10 : label+10+sizeof(separator)-1;
}

static int numbered_title(char *out, size_t capacity, const char *name, unsigned ordinal) {
    return snprintf(out,capacity,"%s%s（%u）",name,strchr(name,'/') ? "" : " ",ordinal);
}

static unsigned legacy_excerpt_number(excerpt_render_t *render, unsigned chapter, const char *label) {
    uint32_t hash = UINT32_C(2166136261);
    for (const unsigned char *p=(const unsigned char *)label; *p; ++p)
        hash = (hash ^ *p) * UINT32_C(16777619);
    for (size_t i=0; i<render->group_count; ++i)
        if (render->groups[i].chapter == chapter && render->groups[i].label_hash == hash)
            return ++render->groups[i].count;
    if (render->group_count == render->group_capacity) {
        size_t capacity = render->group_capacity ? render->group_capacity*2 : 8;
        legacy_excerpt_group_t *groups = realloc(render->groups,capacity*sizeof(*groups));
        if (!groups) return 0;
        render->groups = groups;
        render->group_capacity = capacity;
    }
    render->groups[render->group_count++] = (legacy_excerpt_group_t){chapter,1,hash};
    return 1;
}

static void append_excerpt_block(html_text_t *text, const char *value, size_t bytes,
                                 uint8_t level, bool date) {
    text->blocks[text->count++] = (blk_t){
        .offset=text->len,.len=bytes,.heading=level != 0,.heading_level=level,
        .image=-1,.small_caption=date,.align=date ? HTML_ALIGN_LEFT : HTML_ALIGN_DEFAULT,
        .literal=date,
    };
    memcpy(text->utf8+text->len,value,bytes);
    text->len += bytes;
    text->utf8[text->len++] = '\n';
    text->utf8[text->len] = 0;
}

static esp_err_t render_excerpt(excerpt_render_t *render, const book_excerpt_t *entry) {
    char date[11], title[sizeof(entry->label)+24];
    int title_bytes;
    if (entry->ordinal) {
        snprintf(date,sizeof(date),"%s",entry->date);
        title_bytes = snprintf(title,sizeof(title),"%s",entry->label);
    } else {
        const char *chapter = excerpt_label(entry->label,date);
        unsigned ordinal = legacy_excerpt_number(render,entry->chapter,chapter);
        if (!ordinal) return ESP_ERR_NO_MEM;
        title_bytes = numbered_title(title,sizeof(title),chapter,ordinal);
    }
    if (title_bytes <= 0 || title_bytes >= (int)sizeof(title)) return ESP_ERR_INVALID_SIZE;
    html_text_t *text = render->text;
    size_t quote_bytes = strlen(entry->text);
    size_t bytes = text->len + (size_t)title_bytes + quote_bytes + (date[0] ? 11 : 0) + 3;
    size_t blocks = text->count + (date[0] ? 3 : 2);
    if (bytes > HTML_TEXT_MAX_BYTES || blocks > HTML_TEXT_MAX_BLOCKS) return ESP_ERR_INVALID_SIZE;
    if (bytes > render->byte_capacity) {
        size_t capacity = render->byte_capacity ? render->byte_capacity * 2 : 1024;
        if (capacity < bytes) capacity = bytes;
        char *buffer = realloc(text->utf8,capacity);
        if (!buffer) return ESP_ERR_NO_MEM;
        text->utf8 = buffer;
        render->byte_capacity = capacity;
    }
    if (blocks > render->block_capacity) {
        size_t capacity = render->block_capacity ? render->block_capacity * 2 : 16;
        if (capacity < blocks) capacity = blocks;
        blk_t *buffer = realloc(text->blocks,capacity*sizeof(*buffer));
        if (!buffer) return ESP_ERR_NO_MEM;
        text->blocks = buffer;
        render->block_capacity = capacity;
    }
    append_excerpt_block(text,title,(size_t)title_bytes,2,false);
    if (date[0]) append_excerpt_block(text,date,10,0,true);
    append_excerpt_block(text,entry->text,quote_bytes,0,false);
    return ESP_OK;
}

static esp_err_t index_record(excerpt_change_t *edit, const book_excerpt_t *entry, size_t index,
                              long start, long heading, long quote, long end) {
    if (end < quote || quote < heading || end > MARKDOWN_INPUT_MAX) return ESP_ERR_INVALID_SIZE;
    if (edit->count == edit->capacity) {
        size_t capacity = edit->capacity ? edit->capacity + edit->capacity/2 : 8;
        excerpt_span_t *spans = realloc(edit->spans,capacity*sizeof(*spans));
        if (!spans) return ESP_ERR_NO_MEM;
        edit->spans = spans;
        edit->capacity = capacity;
    }
    if (edit->count) edit->spans[edit->count-1].end = start;
    excerpt_span_t *span = &edit->spans[edit->count++];
    *span = (excerpt_span_t){start,end,entry->offset,entry->chapter};
    const book_excerpt_t *expected = edit->expected;
    if (edit->operation != EXCERPT_APPEND) {
        if (index != edit->index || !same_archive_record(entry,expected)) return ESP_OK;
        edit->matched = true;
        edit->matched_start = start;
        edit->matched_body_end = end;
        edit->matched_heading = heading;
        edit->matched_quote = quote;
        if (edit->replacement) span->offset = edit->replacement->offset;
        return ESP_OK;
    }
    if (same_entry(entry,expected)) edit->matched = true;
    excerpt_numbering_t *numbering = &edit->numbering;
    if (entry->ordinal && entry->section_chapter == expected->section_chapter &&
        entry->section_offset == expected->section_offset && entry->ordinal > numbering->modern_max)
        numbering->modern_max = entry->ordinal;
    if (!entry->ordinal && entry->chapter == expected->chapter) {
        char date[11];
        const char *label = excerpt_label(entry->label,date);
        const char *leaf = strrchr(expected->label,'/');
        if (!strcmp(label,expected->label) || (leaf && !strcmp(label,leaf+1)))
            ++numbering->legacy_count;
    }
    return ESP_OK;
}

static esp_err_t scan(FILE *in, size_t first, book_excerpt_t *list, size_t capacity,
                      size_t *total, excerpt_change_t *change, chapter_ranges_t *chapter,
                      excerpt_render_t *render, bool probe) {
    char *lines = malloc(2 * LINE_CAP + HEADING_CAP);
    book_excerpt_t *entry = malloc(sizeof(*entry));
    if (!lines || !entry) { free(lines); free(entry); return ESP_ERR_NO_MEM; }
    char *line = lines, *heading = lines + LINE_CAP, *quote = heading + HEADING_CAP;
    esp_err_t result = ESP_OK;
    *total = 0;
    bool line_start = true;
    for (;;) {
        long before = ftell(in);
        if (before < 0) { result = ESP_FAIL; break; }
        if (!fgets(line, LINE_CAP, in)) break;
        if (ftell(in) - before != (long)strlen(line)) { result = ESP_FAIL; break; }
        bool record = line_start && !strncmp(line, RECORD_PREFIX, sizeof(RECORD_PREFIX) - 1);
        line_start = strchr(line, '\n') != NULL;
        long next = record ? ftell(in) : -1;
        if (record && next >= 0 && read_entry(in, line, entry, heading, quote)) {
            size_t index = (*total)++;
            if (probe) break;
            if (render) {
                result = render_excerpt(render,entry);
                if (result != ESP_OK) break;
            }
            if (chapter && !collect_range(chapter,entry,index)) { result = ESP_ERR_NO_MEM; break; }
            if (list && index >= first && index - first < capacity) list[index - first] = *entry;
            if (change) {
                long end = ftell(in);
                result = index_record(change,entry,index,before,next,end-(long)strlen(quote),end);
                if (result != ESP_OK) break;
            }
        } else {
            if (next >= 0 && fseek(in, next, SEEK_SET)) { result = ESP_FAIL; break; }
        }
    }
    if (ferror(in)) result = ESP_FAIL;
    if (change && result == ESP_OK) {
        change->input_end = ftell(in);
        if (change->input_end < 0 || change->input_end > MARKDOWN_INPUT_MAX) result = ESP_ERR_INVALID_SIZE;
        else if (change->count) change->spans[change->count-1].end = change->input_end;
    }
    free(entry);
    free(lines);
    return result;
}

esp_err_t book_excerpt_list(const char *source, size_t first, book_excerpt_t *out,
                            size_t capacity, size_t *total) {
    char path[PATH_CAP];
    bool exists;
    esp_err_t result = archive_path(source, path, &exists);
    *total = 0;
    if (result != ESP_OK || !exists) return result;
    FILE *file = fopen(path, "rb");
    if (!file) return ESP_FAIL;
    result = scan(file,first,out,capacity,total,NULL,NULL,NULL,false);
    fclose(file);
    return result;
}

static int compare_ranges(const void *left, const void *right) {
    const book_text_range_t *a = left, *b = right;
    return (a->start > b->start)-(a->start < b->start);
}

static esp_err_t scan_chapter(const char *source, chapter_ranges_t *chapter, bool *archive_exists) {
    *archive_exists = false;
    struct stat root;
    if (stat(BOOK_EXCERPTS_ROOT,&root)) return errno == ENOENT ? ESP_OK : ESP_FAIL;
    if (!S_ISDIR(root.st_mode)) return ESP_FAIL;
    char path[PATH_CAP];
    esp_err_t result = archive_path(source,path,archive_exists);
    if (result != ESP_OK || !*archive_exists) return result;
    FILE *file = fopen(path,"rb");
    if (!file) return ESP_FAIL;
    size_t total;
    result = scan(file,0,NULL,0,&total,NULL,chapter,NULL,false);
    fclose(file);
    return result;
}

esp_err_t book_excerpt_at(const char *source, size_t chapter, const char *text, size_t length,
                         size_t hit, size_t *index, book_excerpt_t *out) {
    chapter_ranges_t found = {.chapter=chapter,.text=text,.length=length,.hit_entry=out,.hit=hit};
    bool exists;
    esp_err_t result = scan_chapter(source,&found,&exists);
    if (result != ESP_OK) return result;
    if (!found.hit_bytes) return ESP_ERR_NOT_FOUND;
    *index = found.hit_index;
    return ESP_OK;
}

esp_err_t book_excerpt_chapter_ranges(const char *source, size_t chapter, const char *text, size_t length,
                                      book_text_range_t **ranges, size_t *count, bool *archive_exists) {
    *ranges = NULL;
    *count = 0;
    chapter_ranges_t found = {.chapter=chapter,.text=text,.length=length};
    esp_err_t result = scan_chapter(source,&found,archive_exists);
    if (result != ESP_OK) {
        free(found.ranges);
        return result;
    }
    if (found.count > 1) qsort(found.ranges,found.count,sizeof(*found.ranges),compare_ranges);
    for (size_t i = 0; i < found.count; ++i) {
        book_text_range_t range = found.ranges[i];
        if (*count && range.start <= found.ranges[*count-1].end) {
            if (range.end > found.ranges[*count-1].end) found.ranges[*count-1].end = range.end;
        } else {
            found.ranges[(*count)++] = range;
        }
    }
    *ranges = found.ranges;
    return ESP_OK;
}

static void write_position(FILE *out, const book_excerpt_t *entry, const book_excerpt_t *section,
                           unsigned ordinal) {
    fprintf(out,RECORD_PREFIX "%u %lu %08lx ",entry->chapter,(unsigned long)entry->offset,
            (unsigned long)entry->context);
    if (ordinal) fprintf(out,"%u %lu %u ",section->section_chapter,(unsigned long)section->section_offset,ordinal);
    fputs("-->\n",out);
}

static void write_quote(FILE *out, const char *text, const char *date) {
    if (date[0]) fprintf(out,"%s\n\n",date);
    fputs("> ",out);
    for (const unsigned char *p = (const unsigned char *)text; *p; ++p) {
        if (punctuation(*p)) fputc('\\',out);
        fputc(*p == '\r' || *p == '\n' ? ' ' : *p,out);
    }
    fputc('\n',out);
}

static bool copy_span(FILE *in, FILE *out, long start, long end) {
    if (start > end) return false;
    if (start == end) return true;
    if (ftell(in) != start && fseek(in,start,SEEK_SET)) return false;
    char buffer[512];
    while (start < end) {
        size_t bytes = (size_t)(end-start);
        if (bytes > sizeof(buffer)) bytes = sizeof(buffer);
        if (fread(buffer,1,bytes,in) != bytes || fwrite(buffer,1,bytes,out) != bytes) return false;
        start += (long)bytes;
    }
    return true;
}

static int compare_spans(const void *left, const void *right) {
    const excerpt_span_t *a = left, *b = right;
    if (a->chapter != b->chapter) return (a->chapter > b->chapter) - (a->chapter < b->chapter);
    if (a->offset != b->offset) return (a->offset > b->offset) - (a->offset < b->offset);
    return (a->start > b->start) - (a->start < b->start);
}

static esp_err_t write_new_record(FILE *out, const excerpt_change_t *edit) {
    const book_excerpt_t *entry = edit->expected;
    excerpt_numbering_t numbering = edit->numbering;
    unsigned ordinal = numbering.modern_max > numbering.legacy_count ?
                       numbering.modern_max : numbering.legacy_count;
    char title[sizeof(entry->label)];
    int length = ordinal == UINT_MAX ? -1 : numbered_title(title,sizeof(title),entry->label,ordinal+1);
    if (length <= 0 || length >= (int)sizeof(title)) return ESP_ERR_INVALID_SIZE;
    fputc('\n',out);
    write_position(out,entry,entry,ordinal+1);
    fprintf(out,"## %s\n",title);
    write_quote(out,entry->text,entry->date);
    fputc('\n',out);
    return ferror(out) ? ESP_FAIL : ESP_OK;
}

static esp_err_t write_archive(FILE *in, FILE *out, const char *source, excerpt_change_t *edit) {
    if (in) {
        long head = edit->count ? edit->spans[0].start : edit->input_end;
        if (!copy_span(in,out,0,head)) return ESP_FAIL;
    } else {
        fputs(SOURCE_PREFIX,out);
        for (const unsigned char *p = (const unsigned char *)source; *p; ++p) fprintf(out,"%02x",*p);
        fputs(" -->\n",out);
    }

    // Sort on source position and use file order for ties. Copy raw Markdown in bounded chunks.
    if (edit->count > 1) qsort(edit->spans,edit->count,sizeof(*edit->spans),compare_spans);
    bool pending = edit->operation == EXCERPT_APPEND;
    excerpt_span_t added = {.start=LONG_MAX,.chapter=edit->expected->chapter,.offset=edit->expected->offset};
    for (size_t i = 0; i < edit->count; ++i) {
        const excerpt_span_t *span = &edit->spans[i];
        if (pending && compare_spans(&added,span) < 0) {
            esp_err_t result = write_new_record(out,edit);
            if (result != ESP_OK) return result;
            pending = false;
        }
        long start = span->start;
        if (edit->matched && start == edit->matched_start) {
            if (edit->replacement) {
                write_position(out,edit->replacement,edit->expected,edit->expected->ordinal);
                // Keep the original heading and date bytes, including a date embedded in a legacy title.
                if (!copy_span(in,out,edit->matched_heading,edit->matched_quote)) return ESP_FAIL;
                write_quote(out,edit->replacement->text,"");
            }
            start = edit->matched_body_end;
        }
        if (!copy_span(in,out,start,span->end)) return ESP_FAIL;
    }
    if (pending) return write_new_record(out,edit);
    return ferror(out) ? ESP_FAIL : ESP_OK;
}

static esp_err_t change(const char *source, excerpt_change_t *edit) {
    const book_excerpt_t *entry = edit->expected;
    bool append = edit->operation == EXCERPT_APPEND;
    if (!entry || !excerpt_has_text(entry->text)) return ESP_ERR_INVALID_ARG;
    bool exists;
    if (append && mkdir(BOOK_EXCERPTS_ROOT,0775) && errno != EEXIST) return ESP_FAIL;
    char path[PATH_CAP], stage[PATH_CAP + sizeof(STAGE_SUFFIX)], backup[PATH_CAP + sizeof(BACKUP_SUFFIX)];
    esp_err_t result = archive_path(source, path, &exists);
    if (result != ESP_OK) return result;
    if (!exists && !append) return ESP_ERR_NOT_FOUND;
    snprintf(stage, sizeof(stage), "%s" STAGE_SUFFIX, path);
    snprintf(backup, sizeof(backup), "%s" BACKUP_SUFFIX, path);
    FILE *in = exists ? fopen(path, "rb") : NULL;
    if (exists && !in) return ESP_FAIL;
    size_t total = 0;
    if (in) result = scan(in,0,NULL,0,&total,edit,NULL,NULL,false);
    if (result == ESP_OK && !append && !edit->matched) result = ESP_ERR_NOT_FOUND;
    if (result != ESP_OK || (append && edit->matched)) {
        if (in) fclose(in);
        free(edit->spans);
        return result;
    }
    if (edit->operation == EXCERPT_DELETE && total == 1) {
        fclose(in);
        free(edit->spans);
        return book_excerpt_document_delete(path);
    }
    FILE *out = fopen(stage,"wb");
    if (!out) {
        if (in) fclose(in);
        free(edit->spans);
        return ESP_FAIL;
    }
    result = write_archive(in,out,source,edit);
    long bytes = ftell(out);
    if (result == ESP_OK && (bytes < 0 || bytes > MARKDOWN_INPUT_MAX))
        result = ESP_ERR_INVALID_SIZE;
    if (result == ESP_OK && (fflush(out) || fsync(fileno(out)))) result = ESP_FAIL;
    if (fclose(out) && result == ESP_OK) result = ESP_FAIL;
    if (in) fclose(in);
    free(edit->spans);
    if (result != ESP_OK) { remove(stage); return result; }
    if ((exists && !remove_if_present(backup)) || (!exists && !clear_pin(path))) {
        remove(stage);
        return ESP_FAIL;
    }
    if (exists && rename(path, backup)) {
        remove(stage);
        return ESP_FAIL;
    }
    if (rename(stage, path)) {
        if (exists) (void)rename(backup, path);
        remove(stage);
        return ESP_FAIL;
    }
    if (exists) remove(backup);
    return ESP_OK;
}

esp_err_t book_excerpt_save(const char *source, const book_excerpt_t *entry) {
    excerpt_change_t edit = {.operation=EXCERPT_APPEND,.expected=entry};
    return change(source,&edit);
}

esp_err_t book_excerpt_replace(const char *source, size_t index, const book_excerpt_t *expected,
                              const book_excerpt_t *replacement) {
    if (!expected || !replacement || replacement->chapter != expected->chapter ||
        !excerpt_has_text(replacement->text)) return ESP_ERR_INVALID_ARG;
    excerpt_change_t edit = {.operation=EXCERPT_REPLACE,.index=index,.expected=expected,.replacement=replacement};
    return change(source,&edit);
}

esp_err_t book_excerpt_delete(const char *source, size_t index, const book_excerpt_t *expected) {
    excerpt_change_t edit = {.operation=EXCERPT_DELETE,.index=index,.expected=expected};
    return change(source,&edit);
}

static esp_err_t scan_excerpt_document(FILE *file, html_text_t *text) {
    char prefix[sizeof(SOURCE_PREFIX)-1];
    if (fread(prefix,1,sizeof(prefix),file) != sizeof(prefix) ||
        memcmp(prefix,SOURCE_PREFIX,sizeof(prefix))) {
        if (ferror(file) || fseek(file,0,SEEK_SET)) return ESP_FAIL;
        return ESP_ERR_NOT_SUPPORTED;
    }
    // The first line is archive metadata, even if the untrusted path is malformed.
    int ch;
    do { ch = fgetc(file); } while (ch != '\n' && ch != EOF);
    excerpt_render_t render = {.text=text};
    size_t total = 0;
    esp_err_t err = scan(file,0,NULL,0,&total,NULL,NULL,text ? &render : NULL,!text);
    free(render.groups);
    if (err == ESP_OK && !total) err = ESP_ERR_NOT_FOUND;
    if (text) {
        if (err == ESP_OK) text->utf8[--text->len] = 0;
        else html_text_free(text);
    }
    return err;
}

esp_err_t book_excerpt_document_load(FILE *file, html_text_t *text) {
    return scan_excerpt_document(file,text);
}

esp_err_t book_excerpt_documents(document_entry_t **entries, size_t *count) {
    *entries = NULL;
    *count = 0;
    DIR *directory = opendir(BOOK_EXCERPTS_ROOT);
    if (!directory) return errno == ENOENT ? ESP_OK : ESP_FAIL;
    struct dirent *item;
    // 恢复完备份再枚举，避免同一文件因目录游标位置出现两次。/ Recover first so cursor position cannot duplicate a document.
    while ((item = readdir(directory))) {
        if (!suffix(item->d_name, ".md" BACKUP_SUFFIX)) continue;
        char path[PATH_CAP + sizeof(BACKUP_SUFFIX)];
        int length = snprintf(path, sizeof(path), BOOK_EXCERPTS_ROOT "/%s", item->d_name);
        if (length <= 0 || (size_t)length >= sizeof(path)) continue;
        path[length - sizeof(BACKUP_SUFFIX) + 1] = 0;
        if (!recover(path)) { closedir(directory); return ESP_FAIL; }
    }
    rewinddir(directory);
    size_t capacity = 0;
    esp_err_t result = ESP_OK;
    while ((item = readdir(directory))) {
        if (item->d_name[0] == '.' || !suffix(item->d_name, ".md")) continue;
        char path[PATH_CAP];
        int length = snprintf(path, sizeof(path), BOOK_EXCERPTS_ROOT "/%s", item->d_name);
        struct stat st;
        if (length < 0 || (size_t)length >= sizeof(path) || stat(path, &st) ||
            !S_ISREG(st.st_mode) || st.st_size < 0 || st.st_size > MARKDOWN_INPUT_MAX) continue;
        FILE *file = fopen(path,"rb");
        if (!file) continue;
        esp_err_t content = scan_excerpt_document(file,NULL);
        fclose(file);
        if (content == ESP_ERR_NO_MEM) { result = content; break; }
        if (content != ESP_OK) continue;
        if (*count == capacity) {
            capacity = capacity ? capacity * 2 : 8;
            document_entry_t *grown = realloc(*entries, capacity * sizeof(*grown));
            if (!grown) { result = ESP_ERR_NO_MEM; break; }
            *entries = grown;
        }
        document_entry_t *entry = &(*entries)[(*count)++];
        *entry = (document_entry_t){.size = (uint32_t)st.st_size, .recent = (uint32_t)st.st_mtime};
        entry->pinned = document_pinned(path);
        strcpy(entry->path, path);
        size_t name_len = strlen(item->d_name) - 3;
        if (name_len >= sizeof(entry->name)) name_len = sizeof(entry->name) - 1;
        memcpy(entry->name, item->d_name, name_len);
        struct tm date;
        if (st.st_mtime > 0 && localtime_r(&st.st_mtime, &date))
            strftime(entry->date, sizeof(entry->date), "%Y-%m-%d", &date);
    }
    closedir(directory);
    return result;
}

static size_t next_cp(const char *text, size_t at, size_t end) {
    for (++at; at < end && ((unsigned char)text[at] & 0xc0) == 0x80; ++at) {}
    return at;
}

static bool sentence_end(const char *text, size_t start, size_t i, size_t next, size_t end) {
    if (next - i == 3 && (!memcmp(text + i, "。", 3) || !memcmp(text + i, "！", 3) ||
                         !memcmp(text + i, "？", 3))) return true;
    if (text[i] == '!' || text[i] == '?') return true;
    if (text[i] != '.') return false;
    if (next < end && (isalnum((unsigned char)text[next]) || text[next] == '.')) return false;
    size_t word = i;
    while (word > start && isalpha((unsigned char)text[word - 1])) --word;
    if (i - word == 1) return false;
    const char *abbreviations[] = {"Mr", "Mrs", "Ms", "Dr", "Prof", "St", "vs", "etc"};
    for (size_t j = 0; j < sizeof(abbreviations) / sizeof(*abbreviations); ++j)
        if (strlen(abbreviations[j]) == i - word && !strncasecmp(text + word, abbreviations[j], i - word))
            return false;
    return true;
}

static bool trailing(const char *text, size_t n) {
    if (n == 1) return strchr("\"')]!?.", *text) != NULL;
    return n == 3 && (!memcmp(text, "”", 3) || !memcmp(text, "’", 3) || !memcmp(text, "》", 3) ||
                     !memcmp(text, "）", 3) || !memcmp(text, "」", 3) || !memcmp(text, "』", 3) ||
                     !memcmp(text, "！", 3) || !memcmp(text, "？", 3));
}

bool book_excerpt_sentence(const char *text, size_t len, size_t hit, size_t *start, size_t *end) {
    if (hit >= len || text[hit] == '\n' || text[hit] == '\r') return false;
    size_t left = 0, right = len;
    for (size_t i = 0; i < len;) {
        size_t next = next_cp(text, i, len);
        if (sentence_end(text, 0, i, next, len)) {
            while (next < len) {
                size_t after = next_cp(text, next, len);
                if (!trailing(text + next, after - next)) break;
                next = after;
            }
            if (hit < next) { right = next; break; }
            left = next;
        }
        i = next;
    }
    while (left < right && isspace((unsigned char)text[left])) ++left;
    while (right > left && isspace((unsigned char)text[right - 1])) --right;
    if (right == left || right - left > BOOK_EXCERPT_TEXT_MAX) return false;
    *start = left;
    *end = right;
    return true;
}

uint32_t book_excerpt_context(const char *text, size_t len, size_t start, size_t end) {
    uint32_t hash = UINT32_C(2166136261);
    const size_t flank = 48;
    size_t first = start > flank ? start-flank : 0;
    size_t last = len-end > flank ? end+flank : len;
    hash = (hash ^ (uint32_t)(start-first)) * UINT32_C(16777619);
    for (size_t i = first; i < last; ++i)
        hash = (hash ^ (unsigned char)text[i]) * UINT32_C(16777619);
    return hash;
}

bool book_excerpt_find(const char *text, size_t len, const book_excerpt_t *entry, size_t *offset) {
    size_t n = strlen(entry->text);
    if (!text || !n || n > len) return false;
    size_t saved = entry->offset;
    if (entry_at_saved_position(text,len,entry,n)) {
        *offset = saved;
        return true;
    }
    size_t answer = SIZE_MAX;
    for (const char *found = text; (found = strchr(found,entry->text[0])); ++found) {
        size_t pos = (size_t)(found-text);
        if (pos > len-n) break;
        if (!quote_matches(found,entry->text,n) ||
            book_excerpt_context(text,len,pos,pos+n) != entry->context) continue;
        if (answer != SIZE_MAX) return false;
        answer = pos;
    }
    if (answer == SIZE_MAX) return false;
    *offset = answer;
    return true;
}
