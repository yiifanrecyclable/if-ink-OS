/* SPDX-License-Identifier: Apache-2.0 */
#include "offline_dictionary.h"

#include <dirent.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

enum { HEADER_BYTES = 20, INDEX_BYTES = 8, FILE_LIMIT = 64 * 1024 * 1024, ENTRY_LIMIT = 1000000 };

static uint32_t le32(const unsigned char *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static bool dictionary_name_valid(const char *name) {
    size_t n = strlen(name);
    return n > 7 && n < DICTIONARY_NAME_MAX && name[0] != '.' && !strchr(name, '/') &&
           !strchr(name, '\\') && !strcmp(name + n - 7, ".ifdict");
}

typedef struct {
    uint32_t count, total;
    char source[3], target[3];
} dictionary_index_t;

static bool language_code(const char code[2]) {
    return code[0] >= 'a' && code[0] <= 'z' && code[1] >= 'a' && code[1] <= 'z';
}

static FILE *open_index(const char *path, dictionary_index_t *index) {
    struct stat st;
    if (stat(path, &st) || !S_ISREG(st.st_mode) || st.st_size < HEADER_BYTES ||
        st.st_size > FILE_LIMIT) return NULL;
    FILE *file = fopen(path, "rb");
    if (!file) return NULL;
    unsigned char header[HEADER_BYTES];
    if (fread(header, 1, sizeof(header), file) == sizeof(header) &&
        !memcmp(header, "IFDICT2", 8)) {
        *index = (dictionary_index_t){
            .count = le32(header + 8), .total = le32(header + 12),
            .source = {header[16], header[17]}, .target = {header[18], header[19]},
        };
        if (index->count && index->count <= ENTRY_LIMIT && index->total == (uint32_t)st.st_size &&
            HEADER_BYTES + index->count * INDEX_BYTES < index->total &&
            language_code(index->source) && language_code(index->target)) return file;
    }
    fclose(file);
    return NULL;
}

static FILE *open_dictionary(const char *name, dictionary_index_t *index) {
    if (!dictionary_name_valid(name)) return NULL;
    char path[sizeof(DICTIONARY_DIR) + DICTIONARY_NAME_MAX];
    snprintf(path, sizeof(path), "%s/%s", DICTIONARY_DIR, name);
    return open_index(path, index);
}

bool dictionary_valid(const char *path) {
    dictionary_index_t index;
    FILE *file = open_index(path, &index);
    if (!file) return false;
    fclose(file);
    return true;
}

static bool dictionary_for_source(const char *name, const char *source, bool *translation) {
    dictionary_index_t index;
    FILE *file = open_dictionary(name, &index);
    if (!file) return false;
    fclose(file);
    *translation = strcmp(index.source, index.target) != 0;
    return !strcmp(index.source, source);
}

static unsigned scan_catalog(const char *source, const char *after, bool prefer_translation,
                             char name[DICTIONARY_NAME_MAX]) {
    name[0] = 0;
    DIR *dir = opendir(DICTIONARY_DIR);
    if (!dir) return 0;
    char first[DICTIONARY_NAME_MAX] = {0};
    bool first_translation = false;
    unsigned count = 0;
    struct dirent *entry;
    while ((entry = readdir(dir))) {
        const char *candidate = entry->d_name;
        bool translation;
        if (!dictionary_for_source(candidate, source, &translation)) continue;
        ++count;
        if (!first[0] || (prefer_translation && translation != first_translation
            ? translation : strcmp(candidate, first) < 0)) {
            strcpy(first, candidate);
            first_translation = translation;
        }
        if (!prefer_translation && strcmp(candidate, after) > 0 &&
            (!name[0] || strcmp(candidate, name) < 0)) strcpy(name, candidate);
    }
    closedir(dir);
    if (!name[0]) strcpy(name, first);
    return count;
}

unsigned dictionary_catalog(const char *source, const char *after, char name[DICTIONARY_NAME_MAX]) {
    return scan_catalog(source, after, false, name);
}

void dictionary_default(const char *source, const char *preferred, char name[DICTIONARY_NAME_MAX]) {
    bool translation;
    if (dictionary_for_source(preferred, source, &translation)) strcpy(name, preferred);
    else scan_catalog(source, "", true, name);
}

static size_t utf8_read(const char *text, size_t size, uint32_t *cp) {
    if (!size) return 0;
    unsigned b = (unsigned char)*text;
    size_t n = b < 0x80 ? 1 : b >= 0xc2 && b < 0xe0 ? 2 :
               b >= 0xe0 && b < 0xf0 ? 3 : b >= 0xf0 && b <= 0xf4 ? 4 : 0;
    if (!n || n > size || !b) return 0;
    *cp = n == 1 ? b : b & (0x7fu >> n);
    for (size_t i = 1; i < n; ++i) {
        b = (unsigned char)text[i];
        if ((b & 0xc0u) != 0x80u) return 0;
        *cp = *cp << 6 | (b & 0x3fu);
    }
    if ((n == 3 && *cp < 0x800) || (n == 4 && *cp < 0x10000) ||
        (*cp >= 0xd800 && *cp <= 0xdfff) || *cp > 0x10ffff) return 0;
    return n;
}

bool dictionary_query_key(const char *text, char key[DICTIONARY_WORD_MAX], bool *chinese) {
    size_t used = 0;
    bool space = false, han = false;
    const char *at = text, *end = text + strlen(text);
    key[0] = 0;
    *chinese = false;
    while (at < end) {
        uint32_t cp;
        size_t n = utf8_read(at, (size_t)(end-at), &cp);
        if (!n) goto invalid;
        if (cp == ' ' || cp == '\t' || cp == '\n' || cp == '\r' || cp == 0xa0 || cp == 0x3000) {
            space = used != 0;
        } else {
            if (cp < 32 || (cp >= 127 && cp < 160)) goto invalid;
            size_t bytes = cp == 0x2019 ? 1 : n;
            if (used + space + bytes >= DICTIONARY_WORD_MAX) goto invalid;
            if (space) key[used++] = ' ';
            space = false;
            han |= dictionary_han(cp);
            if (cp >= 'A' && cp <= 'Z') key[used++] = (char)(cp + ('a'-'A'));
            else if (cp == 0x2019) key[used++] = '\'';
            else { memcpy(key+used,at,n); used += n; }
        }
        at += n;
    }
    key[used] = 0;
    *chinese = han;
    return used != 0;

invalid:
    key[0] = 0;
    return false;
}

static bool connector(uint32_t cp) {
    return cp == '\'' || cp == '-' || cp == 0x2019;
}

bool dictionary_word_range(const char *text, size_t length, size_t offset,
                           char word[DICTIONARY_WORD_MAX], dictionary_range_t *range) {
    *range = (dictionary_range_t){0};
    word[0] = 0;
    if (offset >= length) return false;
    uint32_t touched;
    size_t touched_bytes = utf8_read(text + offset, length - offset, &touched);
    if (!touched_bytes || !dictionary_lookup_character(touched)) return false;
    if (dictionary_han(touched)) {
        memcpy(word, text + offset, touched_bytes);
        word[touched_bytes] = 0;
        *range = (dictionary_range_t){offset, offset + touched_bytes};
        return true;
    }
    size_t first = offset > DICTIONARY_WORD_MAX ? offset - DICTIONARY_WORD_MAX : 0;
    size_t room = length - offset;
    if (room > DICTIONARY_WORD_MAX) length = offset + DICTIONARY_WORD_MAX;
    size_t used = 0;
    for (size_t at = first; at < length;) {
        uint32_t cp;
        size_t n = utf8_read(text + at, length - at, &cp);
        if (!n || !dictionary_english_letter(cp)) { at += n ? n : 1; continue; }
        size_t start = at;
        used = 0;
        do {
            if (used < DICTIONARY_WORD_MAX - 4)
                word[used++] = (char)(cp == 0x2019 ? '\'' : dictionary_english_letter(cp) ? cp | 32u : cp);
            else used = DICTIONARY_WORD_MAX;
            at += n;
            n = utf8_read(text + at, length - at, &cp);
            if (n && connector(cp)) {
                uint32_t next;
                if (!utf8_read(text + at + n, length - at - n, &next) || !dictionary_english_letter(next))
                    break;
            }
        } while (n && (dictionary_english_letter(cp) || connector(cp)));
        if (offset >= start && offset < at && used < DICTIONARY_WORD_MAX) {
            word[used] = 0;
            *range = (dictionary_range_t){start, at};
            return true;
        }
        if (offset < at) break;
    }
    word[0] = 0;
    return false;
}

bool dictionary_word_at(const char *text, size_t length, size_t offset,
                        char word[DICTIONARY_WORD_MAX]) {
    dictionary_range_t range;
    return dictionary_word_range(text, length, offset, word, &range);
}

bool dictionary_selection_key(const char *text, size_t length, dictionary_range_t range,
                              char word[DICTIONARY_WORD_MAX]) {
    if (range.start >= range.end || range.end > length ||
        range.end - range.start >= DICTIONARY_WORD_MAX) return false;
    size_t used = 0;
    bool space = false;
    for (size_t at = range.start; at < range.end;) {
        uint32_t cp;
        size_t n = utf8_read(text + at, range.end - at, &cp);
        if (!n || (cp < 32 && cp != '\r' && cp != '\n' && cp != '\t')) return false;
        if (cp == ' ' || cp == '\r' || cp == '\n' || cp == '\t') {
            space = used != 0;
        } else {
            if (space) word[used++] = ' ';
            if (cp == 0x2019 || (cp >= 'A' && cp <= 'Z')) {
                word[used++] = cp == 0x2019 ? '\'' : (char)(cp | 32u);
            } else {
                memcpy(word + used, text + at, n);
                used += n;
            }
            space = false;
        }
        at += n;
    }
    word[used] = 0;
    return used != 0;
}

static bool mark_pinyin_line(char *definition, size_t capacity) {
    static const char vowels[] = "aeiouv";
    static const char *const marked[][5] = {
        {"ā","á","ǎ","à","a"}, {"ē","é","ě","è","e"}, {"ī","í","ǐ","ì","i"},
        {"ō","ó","ǒ","ò","o"}, {"ū","ú","ǔ","ù","u"}, {"ǖ","ǘ","ǚ","ǜ","ü"},
        {"Ā","Á","Ǎ","À","A"}, {"Ē","É","Ě","È","E"}, {"Ī","Í","Ǐ","Ì","I"},
        {"Ō","Ó","Ǒ","Ò","O"}, {"Ū","Ú","Ǔ","Ù","U"}, {"Ǖ","Ǘ","Ǚ","Ǜ","Ü"},
    };
    const char *newline = strchr(definition, '\n');
    if (!newline) return false;
    char line[192];
    size_t used = 0;
    const char *at = definition;
    while (at < newline) {
        unsigned char letters[24];
        size_t n = 0, vowel = SIZE_MAX;
        while (at < newline && dictionary_english_letter((unsigned char)*at)) {
            if (n == sizeof(letters)) return false;
            unsigned char c = (unsigned char)*at++;
            if ((c | 32u) == 'u' && at < newline && *at == ':') {
                c = c == 'u' ? 'v' : 'V';
                ++at;
            }
            unsigned char l = c | 32u;
            if (strchr(vowels, l)) {
                unsigned char prev = vowel < n ? letters[vowel] | 32u : 0;
                if (l == 'a' || (l == 'e' && prev != 'a') ||
                    (prev != 'a' && prev != 'e' && !(prev == 'o' && l == 'u')))
                    vowel = n;
            }
            letters[n++] = c;
        }
        if (!n || at == newline || *at < '1' || *at > '5') return false;
        unsigned tone = (unsigned)(*at++ - '1');
        if (vowel == SIZE_MAX && tone != 4) return false;
        for (size_t i = 0; i < n; ++i) {
            unsigned char l = letters[i] | 32u;
            const char *form = i == vowel || l == 'v' ?
                marked[strchr(vowels, l) - vowels + (letters[i] < 'a' ? 6 : 0)][i == vowel ? tone : 4] : NULL;
            size_t bytes = form ? strlen(form) : 1;
            if (used + bytes >= sizeof(line)) return false;
            if (form) memcpy(line + used, form, bytes);
            else line[used] = (char)letters[i];
            used += bytes;
        }
        if (at == newline) break;
        if ((*at != ' ' && *at != '\'') || used + 1 >= sizeof(line)) return false;
        line[used++] = *at++;
        if (at == newline) return false;
    }
    size_t tail = strlen(newline) + 1;
    if (!used || used + tail > capacity) return false;
    memmove(definition + used, newline, tail);
    memcpy(definition, line, used);
    return true;
}


bool dictionary_mark_pinyin(char *definition, size_t capacity) {
    bool changed = false;
    char *reading = definition;
    while (strchr(reading, '\n')) {
        changed |= mark_pinyin_line(reading, capacity - (size_t)(reading - definition));
        char *sense = strchr(reading, '\n') + 1;
        char *next = strchr(sense, '\n');
        if (!next) break;
        reading = next + 1;
    }
    return changed;
}

bool dictionary_take_pronunciation(char *definition, bool chinese,
                                   char pronunciation[DICTIONARY_PRONUNCIATION_MAX]) {
    pronunciation[0] = 0;
    const char *end = strchr(definition, '\n');
    if (!end || !end[1]) return false;
    const char *start = definition;
    if (*start == '[' && end[-1] == ']') {
        ++start;
        --end;
    } else if (chinese) {
        // 旧 CC-CEDICT 文件用单独一行带声调的拼音。/ Legacy CC-CEDICT uses a standalone line of marked pinyin.
        bool marked = false;
        for (const char *at = start; at < end;) {
            uint32_t cp;
            size_t n = utf8_read(at, (size_t)(end-at), &cp);
            if (!n) return false;
            if (cp >= 0xc0 && cp <= 0x1dc) marked = true;
            else if (!dictionary_english_letter(cp) && cp != ' ' && cp != '\'') return false;
            at += n;
        }
        if (!marked) return false;
    } else return false;
    size_t len = (size_t)(end - start);
    if (!len || len + 3 > DICTIONARY_PRONUNCIATION_MAX) return false;
    for (const char *at = start; at < end;) {
        uint32_t cp;
        size_t n = utf8_read(at, (size_t)(end-at), &cp);
        if (!n || dictionary_han(cp)) return false;
        at += n;
    }
    pronunciation[0] = '[';
    memcpy(pronunciation + 1, start, len);
    pronunciation[len + 1] = ']';
    pronunciation[len + 2] = 0;
    const char *body = strchr(end, '\n') + 1;
    memmove(definition, body, strlen(body) + 1);
    return true;
}

static bool valid_definition(const char *text, size_t length) {
    for (size_t i = 0; i < length;) {
        uint32_t cp;
        size_t n = utf8_read(text + i, length - i, &cp);
        if (!n || (cp < 32 && cp != '\n') || (cp >= 127 && cp < 160)) return false;
        i += n;
    }
    return true;
}

static dictionary_result_t lookup_index(FILE *file, uint32_t count, uint32_t total,
                                        const char *word, char definition[DICTIONARY_TEXT_MAX]) {
    definition[0] = 0;
    uint32_t lo = 0, hi = count, start = HEADER_BYTES + count * INDEX_BYTES;
    dictionary_result_t result = DICTIONARY_NOT_FOUND;
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2;
        unsigned char index[INDEX_BYTES];
        if (fseek(file, HEADER_BYTES + mid * INDEX_BYTES, SEEK_SET) ||
            fread(index, 1, sizeof(index), file) != sizeof(index)) goto invalid;
        uint32_t at = le32(index), length = le32(index + 4);
        char key[DICTIONARY_WORD_MAX];
        if (at < start || at >= total || length < 3 || length > sizeof(key) + DICTIONARY_TEXT_MAX ||
            length > total - at || fseek(file, at, SEEK_SET)) goto invalid;
        size_t key_limit = length - 1;
        if (key_limit > sizeof(key)) key_limit = sizeof(key);
        size_t read = fread(key, 1, key_limit, file);
        char *tab = memchr(key, '\t', read);
        if (read != key_limit || !tab || tab == key || memchr(key, 0, (size_t)(tab - key))) goto invalid;
        *tab = 0;
        int comparison = strcmp(word, key);
        if (comparison < 0) hi = mid;
        else if (comparison > 0) lo = mid + 1;
        else {
            size_t key_bytes = (size_t)(tab - key) + 1;
            length -= key_bytes;
            if (length >= DICTIONARY_TEXT_MAX || fseek(file, at + key_bytes, SEEK_SET) ||
                fread(definition, 1, length, file) != length || !valid_definition(definition, length))
                goto invalid;
            definition[length] = 0;
            result = DICTIONARY_FOUND;
            break;
        }
    }
    return result;

invalid:
    definition[0] = 0;
    return DICTIONARY_INVALID;
}

dictionary_result_t dictionary_lookup(const char *name, const char *word,
                                      char definition[DICTIONARY_TEXT_MAX]) {
    definition[0] = 0;
    dictionary_index_t index;
    FILE *file = open_dictionary(name, &index);
    if (!file) return DICTIONARY_INVALID;
    dictionary_result_t result = lookup_index(file, index.count, index.total, word, definition);
    fclose(file);
    return result;
}

dictionary_result_t dictionary_lookup_range(const char *name, const char *text, size_t length,
    size_t offset, char word[DICTIONARY_WORD_MAX], char definition[DICTIONARY_TEXT_MAX],
    dictionary_range_t *range) {
    definition[0] = 0;
    if (!dictionary_word_range(text, length, offset, word, range)) return DICTIONARY_NOT_FOUND;
    if ((unsigned char)word[0] < 0x80) return dictionary_lookup(name, word, definition);

    dictionary_index_t index;
    FILE *file = open_dictionary(name, &index);
    if (!file) return DICTIONARY_INVALID;
    enum { MAX_HAN = 4 };
    size_t starts[MAX_HAN], ends[MAX_HAN];
    unsigned left = 1, right = 0;
    starts[0] = offset;
    while (left < MAX_HAN && starts[left - 1] > 0) {
        size_t at = starts[left - 1] - 1;
        while (at && ((unsigned char)text[at] & 0xc0) == 0x80) --at;
        uint32_t cp;
        if (utf8_read(text + at, starts[left - 1] - at, &cp) != starts[left - 1] - at || !dictionary_han(cp))
            break;
        starts[left++] = at;
    }
    for (size_t at = offset; right < MAX_HAN && at < length;) {
        uint32_t cp;
        size_t n = utf8_read(text + at, length - at, &cp);
        if (!n || !dictionary_han(cp)) break;
        at += n;
        ends[right++] = at;
    }
    dictionary_result_t result = DICTIONARY_NOT_FOUND;
    for (unsigned width = MAX_HAN; right && width > 0; --width) {
        for (unsigned i = 0; i < width && i < left; ++i) {
            unsigned j = width - i - 1;
            if (j >= right) continue;
            char candidate[MAX_HAN * 4 + 1];
            size_t n = ends[j] - starts[i];
            memcpy(candidate, text + starts[i], n);
            candidate[n] = 0;
            result = lookup_index(file, index.count, index.total, candidate, definition);
            if (result == DICTIONARY_FOUND) {
                strcpy(word, candidate);
                *range = (dictionary_range_t){starts[i], ends[j]};
            }
            if (result != DICTIONARY_NOT_FOUND) goto done;
        }
    }
done:
    fclose(file);
    return result;
}

dictionary_result_t dictionary_lookup_at(const char *name, const char *text, size_t length,
    size_t offset, char word[DICTIONARY_WORD_MAX], char definition[DICTIONARY_TEXT_MAX]) {
    dictionary_range_t range;
    return dictionary_lookup_range(name, text, length, offset, word, definition, &range);
}
