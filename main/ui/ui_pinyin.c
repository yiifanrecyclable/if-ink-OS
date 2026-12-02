/* SPDX-License-Identifier: Apache-2.0
 * Read sorted fixed-size records without loading the pack or keeping a TF handle.
 */
#include "ui_pinyin.h"
#include "read_pico_search.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>

enum { HEADER_BYTES = 16, ROW_BYTES = 64, KEY_BYTES = 33 };

static uint32_t le32(const unsigned char *p) {
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static input_pack_format_t header(FILE *file, uint32_t *count) {
    unsigned char data[HEADER_BYTES];
    if (fread(data,1,sizeof(data),file) != sizeof(data)) return INPUT_PACK_INVALID;
    bool bilingual = !memcmp(data,"IFPY002",8);
    if (!bilingual && memcmp(data,"IFPY001",8)) return INPUT_PACK_INVALID;
    *count = le32(data+8);
    uint32_t notice = le32(data+12);
    if (!*count || *count > (bilingual ? 200000u : 100000u) ||
        notice > (bilingual ? 8192u : 0u) || fseek(file,0,SEEK_END) ||
        ftell(file) != HEADER_BYTES + ROW_BYTES*(long)*count + notice) return INPUT_PACK_INVALID;
    return bilingual ? INPUT_PACK_BILINGUAL : INPUT_PACK_PINYIN;
}

input_pack_format_t ui_input_dictionary_format(const char *path) {
    FILE *file = fopen(path,"rb");
    if (!file) return INPUT_PACK_INVALID;
    uint32_t count;
    input_pack_format_t format = header(file,&count);
    fclose(file);
    return format;
}

bool ui_input_dictionary_version_parts(const char *version, unsigned parts[3]) {
    memset(parts,0,3*sizeof(*parts));
    for (unsigned part=0; part<3; ++part) {
        unsigned digits = 0;
        while (*version >= '0' && *version <= '9') {
            if (++digits > 7) return false;
            parts[part] = parts[part]*10 + (unsigned)(*version++-'0');
        }
        if (!digits) return false;
        if (!*version) return true;
        if (*version++ != '.') return false;
    }
    return false;
}

bool ui_input_dictionary_version(const char *path, char out[UI_INPUT_DICTIONARY_VERSION_BYTES]) {
    out[0] = 0;
    FILE *file = fopen(path,"rb");
    if (!file) return false;
    uint32_t count;
    input_pack_format_t format = header(file,&count);
    if (format == INPUT_PACK_BILINGUAL) {
        char line[sizeof("Version: ") + UI_INPUT_DICTIONARY_VERSION_BYTES + 1];
        if (!fseek(file,HEADER_BYTES+(long)count*ROW_BYTES,SEEK_SET) &&
            fgets(line,sizeof(line),file) && !strncmp(line,"Version: ",9)) {
            char *version = line+9, *newline = strchr(version,'\n');
            unsigned parts[3];
            if (newline && newline-version < UI_INPUT_DICTIONARY_VERSION_BYTES) {
                *newline = 0;
                if (ui_input_dictionary_version_parts(version,parts)) strcpy(out,version);
            }
        }
    }
    fclose(file);
    return format != INPUT_PACK_INVALID;
}

static bool ascii_letters(const char *text) {
    if (!*text) return false;
    for (; *text; ++text) if (*text < 'a' || *text > 'z') return false;
    return true;
}

static bool read_record(FILE *file, bool bilingual, char row[ROW_BYTES]) {
    if (fread(row,1,ROW_BYTES,file) != ROW_BYTES ||
        !memchr(row,0,KEY_BYTES) || !memchr(row+KEY_BYTES,0,ROW_BYTES-KEY_BYTES)) return false;
    const char *word = row + KEY_BYTES;
    size_t n = strlen(word);
    if (!n || n >= UI_PINYIN_WORD_BYTES) return false;
    if (bilingual && row[0] == '@')
        return ascii_letters(row+1) && ascii_letters(word) &&
               strlen(row+1) >= 3 && n > strlen(row+1) && !strncmp(row+1,word,strlen(row+1));
    if (!ascii_letters(row) || n < 6 || n > 12 || n%3) return false;
    for (size_t i=0; i<n; i+=3) {
        unsigned char a=word[i], b=word[i+1], c=word[i+2];
        if (a<0xe4 || a>0xe9 || (b&0xc0)!=0x80 || (c&0xc0)!=0x80) return false;
        uint32_t cp=((a&15)<<12)|((b&63)<<6)|(c&63);
        if (cp<0x4e00 || cp>0x9fff) return false;
    }
    return true;
}

static bool seek_record(FILE *file, uint32_t index) {
    return !fseek(file,HEADER_BYTES+(long)index*ROW_BYTES,SEEK_SET);
}

static bool bound(FILE *file, uint32_t count, const char *key, bool upper,
                  bool bilingual, uint32_t *index) {
    uint32_t low=0, high=count;
    char row[ROW_BYTES];
    while (low<high) {
        uint32_t mid=low+(high-low)/2;
        if (!seek_record(file,mid) || !read_record(file,bilingual,row)) return false;
        int cmp=strcmp(row,key);
        if (cmp<0 || (upper && cmp==0)) low=mid+1;
        else high=mid;
    }
    *index=low;
    return true;
}

static size_t phrases(const char *path, const char *key,
                      char (*out)[UI_PINYIN_WORD_BYTES], size_t cap, size_t skip,
                      size_t *total, bool *available) {
    *available=false;
    *total=0;
    FILE *file=fopen(path,"rb");
    if (!file) return 0;
    uint32_t count,first;
    size_t filled=0;
    char row[ROW_BYTES];
    input_pack_format_t format = header(file,&count);
    if (format == INPUT_PACK_INVALID) goto finish;
    bool bilingual = format == INPUT_PACK_BILINGUAL;
    if (key[0] == '@' && !bilingual) {
        *available = true;
        goto finish;
    }
    if (!bound(file,count,key,false,bilingual,&first)) goto finish;
    uint32_t at = skip < count-first ? first+(uint32_t)skip : count;
    if (at < count && !seek_record(file,at)) goto finish;
    while (at < count && filled < cap) {
        if (!read_record(file,bilingual,row)) {
            filled=0;
            goto finish;
        }
        if (strcmp(row,key)) break;
        memcpy(out[filled++],row+KEY_BYTES,strlen(row+KEY_BYTES)+1);
        ++at;
    }
    *total = skip+filled;
    if (!filled && skip) {
        uint32_t last;
        if (!bound(file,count,key,true,bilingual,&last)) goto finish;
        *total=last-first;
    }
    *available=true;
finish:
    fclose(file);
    return filled;
}

static size_t lookup_candidates(const char *key,char (*out)[UI_PINYIN_WORD_BYTES],
                                size_t cap,size_t skip,size_t *total) {
    bool available;
    size_t n = phrases(UI_INPUT_DICTIONARY_PATH,key,out,cap,skip,total,&available);
    if (available) return n;
    // FatFs cannot rename over a file; the old pack is accessible during interrupted replacement.
    return phrases(UI_INPUT_DICTIONARY_BACKUP,key,out,cap,skip,total,&available);
}

size_t ui_pinyin_candidates(const char *pinyin,char (*out)[UI_PINYIN_WORD_BYTES],size_t cap,size_t skip,
                            bool include_phrases) {
    if (!pinyin || !out || !cap || cap>6 || strnlen(pinyin,33)>=33 || !ascii_letters(pinyin)) return 0;
    size_t total=0, filled=0;
    if (include_phrases && pinyin[1]) filled=lookup_candidates(pinyin,out,cap,skip,&total);
    if (filled==cap) return filled;
    uint32_t chars[6];
    size_t n=read_pico_search_candidates(pinyin,chars,cap-filled,skip>total?skip-total:0);
    for (size_t i=0; i<n; ++i) {
        uint32_t cp=chars[i];
        char *word=out[filled++];
        word[0]=0xe0|(cp>>12);word[1]=0x80|((cp>>6)&63);word[2]=0x80|(cp&63);word[3]=0;
    }
    return filled;
}

size_t ui_english_candidates(const char *prefix,char (*out)[UI_PINYIN_WORD_BYTES],size_t cap,size_t skip) {
    if (!prefix || !out || !cap || cap>6) return 0;
    size_t length=strnlen(prefix,UI_PINYIN_WORD_BYTES);
    if (length<3 || length>=UI_PINYIN_WORD_BYTES-1 || !ascii_letters(prefix)) return 0;
    char key[KEY_BYTES]="@";
    memcpy(key+1,prefix,length+1);
    size_t total;
    return lookup_candidates(key,out,cap,skip,&total);
}
