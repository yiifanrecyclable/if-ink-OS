/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 *
 * 可变 TTF：卡上按需读扇区，glyf/gvar 能装下就整表进 PSRAM；字形按
 * codepoint/字号/字重缓存。内置字体是 Noto Sans SC Medium 子集。
 *
 * Variable TTF: sector I/O from the card; glyf/gvar map into PSRAM when
 * they fit. Glyphs are cached by codepoint, size and weight. The built-in
 * font is a Noto Sans SC Medium subset.
 */

#include "ttf_font.h"
#include "ttf_justify.h"

#include <dirent.h>
#include <fcntl.h>
#include <limits.h>
#include <math.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include "settings.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static void* ttf_malloc(size_t size, void* userdata) {
    (void)userdata;
    return heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
}

static void ttf_free(void* ptr, void* userdata) {
    (void)userdata;
    heap_caps_free(ptr);
}

#define STBTT_malloc(x, u) ttf_malloc((x), (u))
#define STBTT_free(x, u) ttf_free((x), (u))
#define STBTT_assert(x) do { if (!(x)) ESP_LOGE("ttf", "assert %s", #x); } while (0)
#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "stb_truetype.h"
#pragma GCC diagnostic pop

/* ---- 调参 / Tunables ---- */
// 光栅化位图 LRU 上限，PSRAM。/ Raster bitmap LRU cap, PSRAM.
#define TTF_CACHE_LIMIT (1536 * 1024)
// 哈希桶数。/ Hash buckets.
#define TTF_CACHE_BUCKETS 256
// 两档字号的像素高，对齐 ui_kit 正文/标题。/ Small/large px, matches ui_kit body/title.
#define TTF_PIXEL_SMALL 43
#define TTF_PIXEL_LARGE 67
// 打开字体时顺读进 PSRAM 的 glyf 切片上限。/ Max glyf slice mapped into PSRAM at open.
#define TTF_GLYF_ARENA 131072
// 复合字形展开深度。/ Composite glyph walk limit.
#define TTF_TREE_MAX 48
// 简单轮廓点数；变体表多 4 个幻点。/ Simple-glyph points; gvar adds 4 phantom points.
#define TTF_MAX_PTS 512
#define TTF_MAX_VAR_PTS (TTF_MAX_PTS + 4)
// 单字形 gvar 切片缓冲。/ Per-glyph gvar slice buffer.
#define TTF_GVAR_SLICE_MAX 2048
// 可变字重轴的通用边界；静态内建字体忽略此轴。/ Generic variable-weight bounds; the static built-in font ignores this axis.
#define TTF_WGHT_MIN 300
#define TTF_WGHT_MAX 800
#define TTF_WGHT_DEF 300
// FatFs 扇区是 4KB；32 槽把最近扇区留在 PSRAM。/ FatFs sector is 4KB; 32 PSRAM slots keep recent sectors.
#define TTF_IO_BLOCK 4096
#define TTF_IO_SLOTS 32
// 预取时合并的连续块上限。/ Max contiguous blocks merged in one prefetch read.
#define TTF_IO_RUN_MAX 8
#define TTF_PREFETCH_MAX 96
#define TTF_GATHER_MAX 96
// glyf+gvar 整表映射的预留与硬顶。/ Reserve and hard cap for whole-table glyf+gvar maps.
#define TTF_MAP_RESERVE (2560u * 1024u)
#define TTF_MAP_MAX (5u * 1024u * 1024u)

static const char* TAG = "ttf_font";

typedef struct glyph_entry {
    uint32_t codepoint;
    uint8_t size;
    int8_t stroke;
    uint16_t weight;
    int16_t width;
    int16_t height;
    int16_t left;
    int16_t top;
    int16_t advance_x;
    uint8_t* bitmap;
    size_t bitmap_bytes;
    struct glyph_entry* hash_next;
    struct glyph_entry* lru_prev;
    struct glyph_entry* lru_next;
} glyph_entry_t;

typedef struct {
    float scale;
    int ascent;
} ttf_size_metrics_t;

typedef struct {
    char tag[4];
    uint32_t offset;
    uint32_t length;
} sfnt_table_t;

/* ---- SD 分块 IO / SD block I/O ---- */
// 字形/gvar 仍按需从文件取。FatFs 扇区是 4KB，但每个新字往往落在不同扇区，
// 1-bit SD 上一次随机读就要好几毫秒。这里用 32 个 4KB 槽把最近扇区留在
// PSRAM；画一行字之前按文件偏移把用到的块排序合并再读。glyf/gvar 若装得
// 下，打开字体时顺读进 PSRAM，之后冷启动不再碰卡。
// Glyphs/gvar are still fetched on demand. FatFs sectors are 4KB, but each
// new glyph usually sits on a different sector; a random 1-bit SD read costs
// several milliseconds. 32×4KB PSRAM slots keep recent sectors. Before a
// line is drawn, needed blocks are sorted and merged. If glyf/gvar fit,
// they are streamed into PSRAM at open so a cold start does not touch the card.
extern const uint8_t builtin_ttf_start[] asm("_binary_builtin_ttf_start");
extern const uint8_t builtin_ttf_end[] asm("_binary_builtin_ttf_end");
typedef struct {
    uint8_t slice[TTF_GVAR_SLICE_MAX];
    int16_t x[TTF_MAX_PTS];
    int16_t y[TTF_MAX_PTS];
    int16_t endpts[64];
    uint8_t on[TTF_MAX_PTS];
    uint8_t flags[TTF_MAX_PTS];
    float dx[TTF_MAX_PTS];
    float dy[TTF_MAX_PTS];
    float tdx[TTF_MAX_PTS];
    float tdy[TTF_MAX_PTS];
    uint8_t setx[TTF_MAX_PTS];
    uint8_t sety[TTF_MAX_PTS];
    int16_t xdel[TTF_MAX_VAR_PTS];
    int16_t ydel[TTF_MAX_VAR_PTS];
    uint16_t pts[TTF_MAX_VAR_PTS];
    uint16_t shared_pts[TTF_MAX_VAR_PTS];
} ttf_work_t;
static ttf_work_t* work;
typedef struct {
    bool sampled;
    float factor, reference_center, face_center;
} ttf_size_calibration_t;
static bool s_normalized_sizes;
// 两个独立有界字体上下文；光栅工作区仍共用，由调用方串行化。/ Two bounded faces share raster scratch; callers serialize drawing.
typedef struct {
    int state_font_fd;
    const uint8_t* state_font_mem;
    uint32_t state_font_mem_len;
    uint32_t state_font_file_pos;
    char state_font_path[TTF_FONT_PATH_MAX];
    int state_packed_root;
    int state_packed_weight;
    uint32_t state_file_glyf_off;
    uint32_t state_file_glyf_len;
    uint8_t* state_file_loca;
    uint32_t state_file_loca_len;
    bool state_loca_long;
    int state_num_glyphs;
    uint8_t* state_glyf_ram;
    uint32_t state_glyf_ram_off;
    uint32_t state_glyf_ram_len;
    uint8_t* state_gvar_ram;
    uint32_t state_gvar_ram_off;
    uint32_t state_gvar_ram_len;
    uint8_t* state_io_data;
    uint8_t* state_io_run_buf;
    uint32_t state_io_base[TTF_IO_SLOTS];
    uint16_t state_io_fill[TTF_IO_SLOTS];
    uint16_t state_io_age[TTF_IO_SLOTS];
    uint16_t state_io_clock;
    uint32_t state_touch_blocks[TTF_PREFETCH_MAX];
    int state_touch_n;
    uint8_t* state_font_data;
    uint32_t state_work_loca_off;
    uint32_t state_work_glyf_off;
    stbtt_fontinfo state_font_info;
    bool state_font_ready;
    ttf_size_metrics_t state_size_metrics[2];
    int state_raw_ascent_units;
    ttf_size_calibration_t state_size_calibration;
    int state_current_weight;
    int state_wght_min;
    int state_wght_def;
    int state_wght_max;
    uint32_t state_file_gvar_off;
    uint32_t state_file_gvar_len;
    uint32_t state_gvar_data_array_off;
    uint32_t* state_gvar_glyph_off;
    int16_t state_shared_tuple_f2dot14[8];
    int state_shared_tuple_count;
    int state_gvar_axis_count;
    bool state_gvar_ready;
    glyph_entry_t* state_cache_buckets[TTF_CACHE_BUCKETS];
    glyph_entry_t* state_lru_head;
    glyph_entry_t* state_lru_tail;
    size_t state_cache_bytes;
} ttf_context_t;
static ttf_context_t s_font_contexts[2]={{.state_font_fd=-1,.state_font_file_pos=UINT32_MAX,.state_packed_root=-1,.state_packed_weight=-1,.state_current_weight=TTF_WGHT_DEF,.state_wght_min=TTF_WGHT_MIN,.state_wght_def=TTF_WGHT_DEF,.state_wght_max=TTF_WGHT_MAX},{.state_font_fd=-1,.state_font_file_pos=UINT32_MAX,.state_packed_root=-1,.state_packed_weight=-1,.state_current_weight=TTF_WGHT_DEF,.state_wght_min=TTF_WGHT_MIN,.state_wght_def=TTF_WGHT_DEF,.state_wght_max=TTF_WGHT_MAX}};
static ttf_context_t *s_active_context=&s_font_contexts[0];
// 名称预览有独立工作槽，其他调用仍按现有绘制锁串行。/ Name previews have a private face; other callers retain the existing draw lock.
static _Thread_local ttf_context_t *s_name_face;
static _Thread_local int s_stroke_adjust;
static atomic_bool s_name_cancel;
#define s_font_context (s_name_face ? s_name_face : s_active_context)
#define font_fd (s_font_context->state_font_fd)
#define font_mem (s_font_context->state_font_mem)
#define font_mem_len (s_font_context->state_font_mem_len)
#define font_file_pos (s_font_context->state_font_file_pos)
#define font_path (s_font_context->state_font_path)
#define packed_root (s_font_context->state_packed_root)
#define packed_weight (s_font_context->state_packed_weight)
#define file_glyf_off (s_font_context->state_file_glyf_off)
#define file_glyf_len (s_font_context->state_file_glyf_len)
#define file_loca (s_font_context->state_file_loca)
#define file_loca_len (s_font_context->state_file_loca_len)
#define loca_long (s_font_context->state_loca_long)
#define num_glyphs (s_font_context->state_num_glyphs)
#define glyf_ram (s_font_context->state_glyf_ram)
#define glyf_ram_off (s_font_context->state_glyf_ram_off)
#define glyf_ram_len (s_font_context->state_glyf_ram_len)
#define gvar_ram (s_font_context->state_gvar_ram)
#define gvar_ram_off (s_font_context->state_gvar_ram_off)
#define gvar_ram_len (s_font_context->state_gvar_ram_len)
#define io_data (s_font_context->state_io_data)
#define io_run_buf (s_font_context->state_io_run_buf)
#define io_base (s_font_context->state_io_base)
#define io_fill (s_font_context->state_io_fill)
#define io_age (s_font_context->state_io_age)
#define io_clock (s_font_context->state_io_clock)
#define touch_blocks (s_font_context->state_touch_blocks)
#define touch_n (s_font_context->state_touch_n)
#define font_data (s_font_context->state_font_data)
#define work_loca_off (s_font_context->state_work_loca_off)
#define work_glyf_off (s_font_context->state_work_glyf_off)
#define font_info (s_font_context->state_font_info)
#define font_ready (s_font_context->state_font_ready)
#define size_metrics (s_font_context->state_size_metrics)
#define raw_ascent_units (s_font_context->state_raw_ascent_units)
#define current_weight (s_font_context->state_current_weight)
#define wght_min (s_font_context->state_wght_min)
#define wght_def (s_font_context->state_wght_def)
#define wght_max (s_font_context->state_wght_max)
#define file_gvar_off (s_font_context->state_file_gvar_off)
#define file_gvar_len (s_font_context->state_file_gvar_len)
#define gvar_data_array_off (s_font_context->state_gvar_data_array_off)
#define gvar_glyph_off (s_font_context->state_gvar_glyph_off)
#define shared_tuple_f2dot14 (s_font_context->state_shared_tuple_f2dot14)
#define shared_tuple_count (s_font_context->state_shared_tuple_count)
#define gvar_axis_count (s_font_context->state_gvar_axis_count)
#define gvar_ready (s_font_context->state_gvar_ready)
#define cache_buckets (s_font_context->state_cache_buckets)
#define lru_head (s_font_context->state_lru_head)
#define lru_tail (s_font_context->state_lru_tail)
#define cache_bytes (s_font_context->state_cache_bytes)
// 两份字形位图合计上限仍为1.5MiB，界面字体不整表映射。/ Keep the combined glyph budget at 1.5MiB; UI does not map whole tables.
static size_t ttf_cache_budget(void){
    if(s_name_face)return 64u*1024u;
    return s_font_context==&s_font_contexts[1]?256u*1024u:1280u*1024u;
}
#ifdef PICO_HOST_SIMULATOR
unsigned ttf_sim_font_loads;
#endif
static bool bench_on;
static ttf_bench_stats_t bench;
static int64_t bench_start_us;
static void name_previews_clear(void);

/* ---- 字节序与文件读 / Endian and file I/O ---- */
static uint16_t be16(const uint8_t* p) {
    return (uint16_t)((p[0] << 8) | p[1]);
}

static uint32_t be32(const uint8_t* p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16)
        | ((uint32_t)p[2] << 8) | p[3];
}

static void put_be16(uint8_t* p, uint16_t v) {
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
}

static void put_be32(uint8_t* p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

static bool io_read_raw(uint32_t offset, void* dst, size_t n) {
    if (font_mem != NULL) {
        if ((uint64_t)offset + n > font_mem_len) return false;
        memcpy(dst, font_mem + offset, n);
        return true;
    }
    if (font_fd < 0) return false;
    const bool measure = !s_name_face && bench_on;
    int64_t t0 = measure ? esp_timer_get_time() : 0;
    bool ok = false;
    do {
        if (font_file_pos != offset) {
            if (lseek(font_fd, (off_t)offset, SEEK_SET) < 0) {
                font_file_pos = UINT32_MAX;
                break;
            }
            font_file_pos = offset;
        }
        uint8_t* out = dst;
        size_t done = 0;
        while (done < n) {
            if (s_name_face && atomic_load_explicit(&s_name_cancel, memory_order_relaxed)) break;
            size_t chunk = n - done;
            size_t limit = s_name_face ? 4096 : 16384;
            if (chunk > limit) chunk = limit;
            ssize_t got = read(font_fd, out + done, chunk);
            if (got <= 0) {
                font_file_pos = UINT32_MAX;
                break;
            }
            done += (size_t)got;
            font_file_pos = offset + (uint32_t)done;
        }
        ok = done == n;
    } while (0);
    if (measure) bench.read_us += esp_timer_get_time() - t0;
    return ok;
}

static void io_reset(void) {
    for (int i = 0; i < TTF_IO_SLOTS; i++) {
        io_base[i] = UINT32_MAX;
        io_fill[i] = 0;
        io_age[i] = 0;
    }
    io_clock = 0;
    touch_n = 0;
}

static void io_unmap(void) {
    heap_caps_free(glyf_ram);
    glyf_ram = NULL;
    glyf_ram_off = 0;
    glyf_ram_len = 0;
    heap_caps_free(gvar_ram);
    gvar_ram = NULL;
    gvar_ram_off = 0;
    gvar_ram_len = 0;
}

static bool io_ensure(void) {
    if (io_data == NULL) {
        io_data = heap_caps_malloc(
            (size_t)TTF_IO_SLOTS * TTF_IO_BLOCK,
            MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT
        );
        if (io_data == NULL) return false;
        io_reset();
    }
    if (io_run_buf == NULL) {
        io_run_buf = heap_caps_malloc(
            (size_t)TTF_IO_RUN_MAX * TTF_IO_BLOCK,
            MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT
        );
    }
    return true;
}

static bool io_from_map(uint32_t off, size_t n, void* dst) {
    if (glyf_ram != NULL && off >= glyf_ram_off
        && off + n <= glyf_ram_off + glyf_ram_len) {
        memcpy(dst, glyf_ram + (off - glyf_ram_off), n);
        return true;
    }
    if (gvar_ram != NULL && off >= gvar_ram_off
        && off + n <= gvar_ram_off + gvar_ram_len) {
        memcpy(dst, gvar_ram + (off - gvar_ram_off), n);
        return true;
    }
    return false;
}

static bool io_mapped_covers(uint32_t off, uint32_t len) {
    if (len == 0) return true;
    if (glyf_ram != NULL && off >= glyf_ram_off
        && off + len <= glyf_ram_off + glyf_ram_len) {
        return true;
    }
    if (gvar_ram != NULL && off >= gvar_ram_off
        && off + len <= gvar_ram_off + gvar_ram_len) {
        return true;
    }
    return false;
}

static int io_find(uint32_t base) {
    for (int i = 0; i < TTF_IO_SLOTS; i++) {
        if (io_base[i] == base) {
            io_age[i] = ++io_clock;
            return i;
        }
    }
    return -1;
}

static int io_victim(void) {
    int empty = -1;
    int best = 0;
    for (int i = 0; i < TTF_IO_SLOTS; i++) {
        if (io_base[i] == UINT32_MAX) {
            empty = i;
            break;
        }
        if (io_age[i] < io_age[best]) best = i;
    }
    return empty >= 0 ? empty : best;
}

static bool io_load_block(uint32_t base) {
    if (io_find(base) >= 0) return true;
    if (io_data == NULL && !io_ensure()) return false;
    int slot = io_victim();
    uint8_t* dst = io_data + (size_t)slot * TTF_IO_BLOCK;
    int64_t t0 = bench_on ? esp_timer_get_time() : 0;
    if (lseek(font_fd, (off_t)base, SEEK_SET) < 0) {
        font_file_pos = UINT32_MAX;
        if (bench_on) bench.read_us += esp_timer_get_time() - t0;
        return false;
    }
    ssize_t got = read(font_fd, dst, TTF_IO_BLOCK);
    if (bench_on) bench.read_us += esp_timer_get_time() - t0;
    if (got <= 0) {
        font_file_pos = UINT32_MAX;
        return false;
    }
    font_file_pos = base + (uint32_t)got;
    io_base[slot] = base;
    io_fill[slot] = (uint16_t)got;
    io_age[slot] = ++io_clock;
    return true;
}

static bool file_read_at(uint32_t offset, void* dst, size_t n) {
    if (n == 0) return true;
    if (s_name_face) return io_read_raw(offset, dst, n);
    if (font_mem != NULL) {
        if (io_from_map(offset, n, dst)) return true;
        return io_read_raw(offset, dst, n);
    }
    if (font_fd < 0) return false;
    if (io_from_map(offset, n, dst)) return true;
    if (io_data == NULL && !io_ensure()) return io_read_raw(offset, dst, n);

    uint8_t* out = dst;
    uint32_t pos = offset;
    size_t left = n;
    while (left > 0) {
        uint32_t base = pos & ~(uint32_t)(TTF_IO_BLOCK - 1);
        uint32_t skip = pos - base;
        if (!io_load_block(base)) return false;
        int slot = io_find(base);
        if (slot < 0 || skip >= io_fill[slot]) return false;
        size_t take = (size_t)io_fill[slot] - skip;
        if (take > left) take = left;
        memcpy(out, io_data + (size_t)slot * TTF_IO_BLOCK + skip, take);
        out += take;
        pos += (uint32_t)take;
        left -= take;
    }
    return true;
}

static void io_touch(uint32_t off, uint32_t len) {
    if (len == 0 || io_mapped_covers(off, len)) return;
    uint32_t a = off & ~(uint32_t)(TTF_IO_BLOCK - 1);
    uint32_t end = off + len;
    while (a < end && touch_n < TTF_PREFETCH_MAX) {
        touch_blocks[touch_n++] = a;
        a += TTF_IO_BLOCK;
    }
}

static int u32_cmp(const void* a, const void* b) {
    uint32_t x = *(const uint32_t*)a;
    uint32_t y = *(const uint32_t*)b;
    if (x < y) return -1;
    if (x > y) return 1;
    return 0;
}

static bool io_load_run(uint32_t base, int blocks) {
    if (blocks <= 1) return io_load_block(base);
    if (blocks > TTF_IO_RUN_MAX) blocks = TTF_IO_RUN_MAX;
    if (io_run_buf == NULL
        || !io_read_raw(base, io_run_buf, (size_t)blocks * TTF_IO_BLOCK)) {
        bool ok = true;
        for (int i = 0; i < blocks; i++) {
            if (!io_load_block(base + (uint32_t)i * TTF_IO_BLOCK)) ok = false;
        }
        return ok;
    }
    for (int i = 0; i < blocks; i++) {
        uint32_t b = base + (uint32_t)i * TTF_IO_BLOCK;
        if (io_find(b) >= 0) continue;
        int slot = io_victim();
        memcpy(
            io_data + (size_t)slot * TTF_IO_BLOCK,
            io_run_buf + (size_t)i * TTF_IO_BLOCK,
            TTF_IO_BLOCK
        );
        io_base[slot] = b;
        io_fill[slot] = TTF_IO_BLOCK;
        io_age[slot] = ++io_clock;
    }
    return true;
}

static void io_flush_touches(void) {
    if (touch_n <= 0) return;
    if (io_data == NULL && !io_ensure()) {
        touch_n = 0;
        return;
    }
    qsort(touch_blocks, (size_t)touch_n, sizeof(touch_blocks[0]), u32_cmp);
    int w = 1;
    for (int i = 1; i < touch_n; i++) {
        if (touch_blocks[i] != touch_blocks[w - 1]) {
            touch_blocks[w++] = touch_blocks[i];
        }
    }
    int i = 0;
    while (i < w) {
        int j = i + 1;
        while (j < w && j - i < TTF_IO_RUN_MAX
               && touch_blocks[j] == touch_blocks[j - 1] + TTF_IO_BLOCK) {
            j++;
        }
        io_load_run(touch_blocks[i], j - i);
        i = j;
    }
    touch_n = 0;
}

static bool try_map_table(
    uint32_t off, uint32_t len, uint8_t** ram, uint32_t* ram_off,
    uint32_t* ram_len, const char* name
) {
    if (s_font_context==&s_font_contexts[1])return false;
    if (*ram != NULL || len < 4096 || len > TTF_MAP_MAX) return false;
    size_t largest = heap_caps_get_largest_free_block(
        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT
    );
    if (largest < (size_t)len + TTF_MAP_RESERVE) {
        ESP_LOGI(
            TAG, "%s %u KB, skip map (largest %u KB)",
            name, (unsigned)(len / 1024), (unsigned)(largest / 1024)
        );
        return false;
    }
    uint8_t* p = heap_caps_malloc(len, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (p == NULL) return false;
    int64_t t0 = esp_timer_get_time();
    if (!io_read_raw(off, p, len)) {
        heap_caps_free(p);
        return false;
    }
    *ram = p;
    *ram_off = off;
    *ram_len = len;
    ESP_LOGI(
        TAG, "mapped %s %u KB in %dms",
        name, (unsigned)(len / 1024),
        (int)((esp_timer_get_time() - t0) / 1000)
    );
    return true;
}

static const char* font_basename(const char* path) {
    const char* slash = strrchr(path, '/');
    return slash != NULL ? slash + 1 : path;
}

// Finder 拷到 FAT 会留下 ._xxx.ttf（AppleDouble）和 .DS_Store，不是真字体。
static bool is_junk_name(const char* name) {
    return name[0] == '.' || strncmp(name, "._", 2) == 0;
}

static bool is_ttf_name(const char* name) {
    if (is_junk_name(name)) return false;
    size_t len = strlen(name);
    return len >= 4 && strcasecmp(name + len - 4, ".ttf") == 0;
}

static void font_stem(const char* path, char* out, size_t n) {
    if (!n) return;
    const char *name = font_basename(path);
    size_t length = strlen(name);
    if (length >= 4 && strcasecmp(name + length - 4, ".ttf") == 0) length -= 4;
    if (length >= n) length = n - 1;
    while (length && ((unsigned char)name[length] & 0xc0) == 0x80) --length;
    memcpy(out, name, length);
    out[length] = '\0';
}

static int font_item_cmp(const void* a, const void* b) {
    const ttf_font_item_t *first = a, *second = b;
    int order = strcasecmp(first->name, second->name);
    return order ? order : strcasecmp(first->path, second->path);
}

// 字体目录按需在 PSRAM 扩容，避免截断 TF 卡上的字体清单。
// Grow the font catalogue on demand in PSRAM to avoid truncating the TF font list.
static ttf_font_item_t *s_catalog;
static int s_catalog_n, s_catalog_capacity;
static bool s_picker_catalog;
static unsigned s_picker_revision;
static uint32_t s_picker_media_epoch;
static char s_picker_directory[TTF_FONT_PATH_MAX];
static int s_picker_checked;

static bool catalog_reserve_next(void) {
    if (s_catalog_n < s_catalog_capacity) return true;
    if (s_catalog_capacity > INT_MAX / 2) return false;
    int capacity = s_catalog_capacity ? 2 * s_catalog_capacity : 24;
    if ((size_t)capacity > SIZE_MAX / sizeof(*s_catalog)) return false;
    ttf_font_item_t *grown = heap_caps_realloc(s_catalog, (size_t)capacity * sizeof(*s_catalog),
                                              MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!grown) return false;
    s_catalog = grown;
    s_catalog_capacity = capacity;
    return true;
}

int ttf_font_scan(void) {
    s_picker_catalog = false;
    s_catalog_n = 0;
    const char *font_dir = app_settings_fonts_dir();
    DIR *dir = opendir(font_dir);
    if (!dir) return 0;
    struct dirent *ent;
    while ((ent = readdir(dir)) != NULL) {
        if (ent->d_type == DT_DIR || !is_ttf_name(ent->d_name)) continue;
        ttf_font_item_t item = {0};
        int length = snprintf(item.path, sizeof(item.path), "%s/%s", font_dir, ent->d_name);
        if (length < 0 || (size_t)length >= sizeof(item.path)) continue;
        font_stem(ent->d_name, item.name, sizeof(item.name));
        if (!item.name[0]) continue;
        if (!catalog_reserve_next()) {
            ESP_LOGW(TAG, "font catalog allocation failed at %d items", s_catalog_n);
            break;
        }
        s_catalog[s_catalog_n++] = item;
    }
    closedir(dir);
    if (s_catalog_n > 1) {
        qsort(s_catalog, (size_t)s_catalog_n, sizeof(s_catalog[0]), font_item_cmp);
    }
    return s_catalog_n;
}

int ttf_font_count(void) {
    return s_catalog_n;
}

const ttf_font_item_t* ttf_font_item(int index) {
    if (index < 0 || index >= s_catalog_n) return NULL;
    return &s_catalog[index];
}

void ttf_font_picker_begin(unsigned revision, uint32_t media_epoch) {
    const char *directory = app_settings_fonts_dir();
    if (s_picker_catalog && revision == s_picker_revision && media_epoch == s_picker_media_epoch &&
        !strcmp(directory, s_picker_directory)) return;
    ttf_font_scan();
    s_picker_catalog = true;
    s_picker_revision = revision;
    s_picker_media_epoch = media_epoch;
    s_picker_checked = 0;
    strlcpy(s_picker_directory, directory, sizeof(s_picker_directory));
#ifdef PICO_HOST_SIMULATOR
    // Each simulator input replay starts a renderer process; build its stable list before replay.
    while (ttf_font_picker_pending()) ttf_font_picker_step();
#endif
}

void ttf_font_picker_invalidate(void) { s_picker_catalog = false; }

bool ttf_font_picker_pending(void) {
    return s_picker_catalog && s_picker_checked < s_catalog_n;
}

bool ttf_font_picker_step(void) {
    if (!ttf_font_picker_pending()) return false;
    ttf_font_item_t *item = &s_catalog[s_picker_checked++];
    item->coverage = ttf_font_path_coverage(item->path);
    return !ttf_font_picker_pending();
}

int ttf_font_picker_count(uint8_t coverage) {
    if (!s_picker_catalog || ttf_font_picker_pending()) return 0;
    int count = 0;
    for (int i = 0; i < s_catalog_n; ++i)
        if ((s_catalog[i].coverage & coverage) == coverage) ++count;
    return count;
}

const ttf_font_item_t *ttf_font_picker_item(int index, uint8_t coverage) {
    if (index < 0 || !s_picker_catalog || ttf_font_picker_pending()) return NULL;
    for (int i = 0; i < s_catalog_n; ++i)
        if ((s_catalog[i].coverage & coverage) == coverage && index-- == 0) return &s_catalog[i];
    return NULL;
}

static int try_open_path(const char* path) {
    int fd = open(path, O_RDONLY);
    if (fd >= 0) {
        strlcpy(font_path, path, sizeof(font_path));
        ESP_LOGI(TAG, "using %s", path);
    }
    return fd;
}

static int open_font_file(const char* preferred) {
    if (preferred == NULL || ttf_font_path_is_builtin(preferred)
        || is_junk_name(font_basename(preferred))) {
        return -1;
    }
    return open(preferred, O_RDONLY);
}

const char* ttf_font_path(void) {
    return font_path;
}

bool ttf_font_path_is_builtin(const char* path) {
    return path == NULL || path[0] == '\0' || strcmp(path, TTF_FONT_BUILTIN) == 0;
}

bool ttf_font_is_builtin(void) {
    return font_ready && font_mem != NULL;
}

const char* ttf_font_display_name(void) {
    static char name[TTF_FONT_NAME_MAX];
    if (ttf_font_is_builtin() || ttf_font_path_is_builtin(font_path)) return "思源黑体（内建）";
    if (font_path[0] == '\0') return "";
    font_stem(font_path, name, sizeof(name));
    return ttf_font_localized_name(name);
}

const char* ttf_font_localized_name(const char* stem) {
    if (!stem) return "";
    if (!strcasecmp(stem, "PicoSans-Medium")) return "思源黑体（标准）";
    if (!strcasecmp(stem, "Song")) return "思源宋体";
    if (!strcasecmp(stem, "Hei")) return "思源黑体";
    if (!strcasecmp(stem, "Kai")) return "思源楷体";
    if (!strcasecmp(stem, "FangSong")) return "思源仿宋";
    if (!strcasecmp(stem, "WenKai")) return "文楷";
    if (!strcasecmp(stem, "KingHwa")) return "京华老宋";
    if (!strcasecmp(stem, "ChillKai")) return "寒蝉正楷";
    if (!strcasecmp(stem, "CangErYunHei05")) return "仓耳云黑05";
    return stem;
}

static bool find_sfnt_table(
    const uint8_t* header, size_t header_len, const char* tag,
    uint32_t* offset, uint32_t* length
) {
    if (header_len < 12) return false;
    uint16_t count = be16(header + 4);
    for (uint16_t i = 0; i < count; i++) {
        size_t rec = 12 + (size_t)i * 16;
        if (rec + 16 > header_len) return false;
        if (memcmp(header + rec, tag, 4) == 0) {
            *offset = be32(header + rec + 8);
            *length = be32(header + rec + 12);
            return true;
        }
    }
    return false;
}

static uint32_t file_glyph_off(int gid) {
    if (gid < 0 || gid > num_glyphs) return 0;
    if (loca_long) return be32(file_loca + (size_t)gid * 4);
    return (uint32_t)be16(file_loca + (size_t)gid * 2) * 2u;
}

static uint32_t file_glyph_len(int gid) {
    if (gid < 0 || gid >= num_glyphs) return 0;
    uint32_t a = file_glyph_off(gid);
    uint32_t b = file_glyph_off(gid + 1);
    return b > a ? b - a : 0;
}

static void set_work_loca(int gid, uint32_t off) {
    uint8_t* loca = font_data + work_loca_off;
    if (loca_long) {
        put_be32(loca + (size_t)gid * 4, off);
    } else {
        put_be16(loca + (size_t)gid * 2, (uint16_t)(off / 2));
    }
}

static bool enqueue_composite_children(
    const uint8_t* blob, uint32_t blob_len, int* tree, int* tree_n
) {
    if (blob_len < 10) return true;
    if ((int16_t)be16(blob) >= 0) return true;

    size_t p = 10;
    while (p + 4 <= blob_len) {
        uint16_t flags = be16(blob + p);
        int gidx = (int)be16(blob + p + 2);
        p += 4;
        if (flags & 1) {
            if (p + 4 > blob_len) break;
            p += 4;
        } else {
            if (p + 2 > blob_len) break;
            p += 2;
        }
        if (flags & (1 << 3)) p += 2;
        else if (flags & (1 << 6)) p += 4;
        else if (flags & (1 << 7)) p += 8;
        if (gidx >= 0 && gidx < num_glyphs) {
            bool seen = false;
            for (int i = 0; i < *tree_n; i++) {
                if (tree[i] == gidx) {
                    seen = true;
                    break;
                }
            }
            if (!seen) {
                if (*tree_n >= TTF_TREE_MAX) return false;
                tree[(*tree_n)++] = gidx;
            }
        }
        if ((flags & (1 << 5)) == 0) break;
    }
    return true;
}

/* ---- gvar 变体 / gvar variation ---- */
static int clamp_weight(int wght) {
    if (wght < wght_min) return wght_min;
    if (wght > wght_max) return wght_max;
    return wght;
}

static float f2dot14(int16_t v) {
    return (float)v / 16384.0f;
}

static float norm_wght(void) {
    int w = current_weight;
    if (w == wght_def) return 0.0f;
    if (w < wght_def) {
        if (wght_def == wght_min) return 0.0f;
        return (float)(w - wght_def) / (float)(wght_def - wght_min);
    }
    if (wght_max == wght_def) return 0.0f;
    return (float)(w - wght_def) / (float)(wght_max - wght_def);
}

static float tuple_scalar(float peak, float start, float end, bool intermediate) {
    float n = norm_wght();
    if (intermediate) {
        if (n < start || n > end) return 0.0f;
        if (n == peak) return 1.0f;
        if (n < peak) {
            if (peak == start) return 1.0f;
            return (n - start) / (peak - start);
        }
        if (peak == end) return 1.0f;
        return (end - n) / (end - peak);
    }
    if (peak == 0.0f) return 1.0f;
    if (n == peak) return 1.0f;
    if (peak > 0.0f && (n < 0.0f || n > peak)) return 0.0f;
    if (peak < 0.0f && (n > 0.0f || n < peak)) return 0.0f;
    return n / peak;
}

static bool read_packed_points(
    const uint8_t** pp, const uint8_t* end, uint16_t* pts, int* n_out
) {
    if (*pp >= end) return false;
    uint8_t b = *(*pp)++;
    if (b == 0) {
        *n_out = -1;
        return true;
    }
    int count = b;
    if (b & 0x80) {
        if (*pp >= end) return false;
        count = ((b & 0x7F) << 8) | *(*pp)++;
    }
    if (count > TTF_MAX_VAR_PTS) return false;
    int n = 0;
    uint16_t last = 0;
    while (n < count) {
        if (*pp >= end) return false;
        uint8_t ctrl = *(*pp)++;
        int words = ctrl & 0x80;
        int run = (ctrl & 0x7F) + 1;
        for (int i = 0; i < run && n < count; i++) {
            uint16_t delta;
            if (words) {
                if (*pp + 2 > end) return false;
                delta = (uint16_t)(((*pp)[0] << 8) | (*pp)[1]);
                *pp += 2;
            } else {
                if (*pp >= end) return false;
                delta = *(*pp)++;
            }
            last = (uint16_t)(last + delta);
            pts[n++] = last;
        }
    }
    *n_out = n;
    return true;
}

static bool read_packed_deltas(
    const uint8_t** pp, const uint8_t* end, int count, int16_t* out
) {
    int n = 0;
    while (n < count) {
        if (*pp >= end) return false;
        uint8_t ctrl = *(*pp)++;
        int run = (ctrl & 0x3F) + 1;
        if (ctrl & 0x80) {
            for (int i = 0; i < run && n < count; i++) out[n++] = 0;
        } else if (ctrl & 0x40) {
            for (int i = 0; i < run && n < count; i++) {
                if (*pp + 2 > end) return false;
                out[n++] = (int16_t)(((*pp)[0] << 8) | (*pp)[1]);
                *pp += 2;
            }
        } else {
            for (int i = 0; i < run && n < count; i++) {
                if (*pp >= end) return false;
                out[n++] = (int8_t)(*(*pp)++);
            }
        }
    }
    return true;
}

// TrueType IUP：按原坐标在两个已赋值点之间插值未赋值点。
static void iup_contour(float* delta, const int16_t* org, int begin, int end) {
    int n = end - begin + 1;
    if (n <= 0) return;
    int first = -1;
    for (int i = 0; i < n; i++) {
        if (!isnan(delta[begin + i])) {
            first = i;
            break;
        }
    }
    if (first < 0) {
        for (int i = 0; i < n; i++) delta[begin + i] = 0.0f;
        return;
    }
    int touched = 0;
    for (int i = 0; i < n; i++) {
        if (!isnan(delta[begin + i])) touched++;
    }
    if (touched == 1) {
        float v = delta[begin + first];
        for (int i = 0; i < n; i++) delta[begin + i] = v;
        return;
    }

    int prev = first;
    for (int step = 1; step <= n; step++) {
        int i = (first + step) % n;
        if (isnan(delta[begin + i]) && step < n) continue;
        int next = i;
        if (step == n) next = first;
        int ia = begin + prev;
        int ib = begin + next;
        int16_t ca = org[ia];
        int16_t cb = org[ib];
        float da = delta[ia];
        float db = delta[ib];
        int j = (prev + 1) % n;
        while (j != next) {
            int ij = begin + j;
            int16_t c = org[ij];
            if (ca == cb) {
                delta[ij] = da;
            } else if ((c <= ca && c <= cb) || (c >= ca && c >= cb)) {
                int16_t da_abs = c >= ca ? (int16_t)(c - ca) : (int16_t)(ca - c);
                int16_t db_abs = c >= cb ? (int16_t)(c - cb) : (int16_t)(cb - c);
                delta[ij] = da_abs <= db_abs ? da : db;
            } else {
                delta[ij] = da + (db - da) * (float)(c - ca) / (float)(cb - ca);
            }
            j = (j + 1) % n;
        }
        prev = next;
        if (step == n) break;
    }
}

static void iup_axis(
    float* delta, const int16_t* org, int n_pts, const int16_t* endpts, int n_contours
) {
    int start = 0;
    for (int c = 0; c < n_contours; c++) {
        int last = endpts[c];
        if (last >= n_pts) last = n_pts - 1;
        if (last >= start) iup_contour(delta, org, start, last);
        start = last + 1;
    }
    for (int i = 0; i < n_pts; i++) {
        if (isnan(delta[i])) delta[i] = 0.0f;
    }
}

static bool decode_simple_xy(
    const uint8_t* blob, uint32_t len,
    int16_t* x, int16_t* y, uint8_t* on, int16_t* endpts,
    int* n_pts, int* n_contours, const uint8_t** ins, uint16_t* ins_len
) {
    if (len < 10) return false;
    int16_t contours = (int16_t)be16(blob);
    if (contours <= 0 || contours > 64) return false;
    if ((uint32_t)(10 + contours * 2 + 2) > len) return false;
    for (int i = 0; i < contours; i++) endpts[i] = (int16_t)be16(blob + 10 + i * 2);
    int n = endpts[contours - 1] + 1;
    if (n <= 0 || n > TTF_MAX_PTS) return false;
    uint16_t ilen = be16(blob + 10 + contours * 2);
    size_t p = (size_t)(12 + contours * 2 + ilen);
    if (p > len) return false;
    *ins = blob + 12 + contours * 2;
    *ins_len = ilen;

    uint8_t* flags = work->flags;
    int i = 0;
    while (i < n) {
        if (p >= len) return false;
        uint8_t f = blob[p++];
        flags[i] = f;
        i++;
        if (f & 0x08) {
            if (p >= len) return false;
            int rep = blob[p++];
            while (rep-- > 0 && i < n) flags[i++] = f;
        }
    }
    int16_t acc = 0;
    for (i = 0; i < n; i++) {
        uint8_t f = flags[i];
        if (f & 0x02) {
            if (p >= len) return false;
            int16_t d = blob[p++];
            acc = (int16_t)(acc + ((f & 0x10) ? d : -d));
        } else if (!(f & 0x10)) {
            if (p + 2 > len) return false;
            acc = (int16_t)(acc + (int16_t)be16(blob + p));
            p += 2;
        }
        x[i] = acc;
        on[i] = (uint8_t)(f & 0x01);
    }
    acc = 0;
    for (i = 0; i < n; i++) {
        uint8_t f = flags[i];
        if (f & 0x04) {
            if (p >= len) return false;
            int16_t d = blob[p++];
            acc = (int16_t)(acc + ((f & 0x20) ? d : -d));
        } else if (!(f & 0x20)) {
            if (p + 2 > len) return false;
            acc = (int16_t)(acc + (int16_t)be16(blob + p));
            p += 2;
        }
        y[i] = acc;
    }
    *n_pts = n;
    *n_contours = contours;
    return true;
}

static uint32_t encode_simple_xy(
    uint8_t* out, uint32_t cap,
    const int16_t* x, const int16_t* y, const uint8_t* on,
    const int16_t* endpts, int n_pts, int n_contours,
    const uint8_t* ins, uint16_t ins_len
) {
    uint32_t need = (uint32_t)(10 + n_contours * 2 + 2 + ins_len + n_pts * 5);
    if (need > cap) return 0;
    put_be16(out, (uint16_t)n_contours);
    int16_t xmin = x[0], xmax = x[0], ymin = y[0], ymax = y[0];
    for (int i = 1; i < n_pts; i++) {
        if (x[i] < xmin) xmin = x[i];
        if (x[i] > xmax) xmax = x[i];
        if (y[i] < ymin) ymin = y[i];
        if (y[i] > ymax) ymax = y[i];
    }
    put_be16(out + 2, (uint16_t)xmin);
    put_be16(out + 4, (uint16_t)ymin);
    put_be16(out + 6, (uint16_t)xmax);
    put_be16(out + 8, (uint16_t)ymax);
    for (int i = 0; i < n_contours; i++) {
        put_be16(out + 10 + i * 2, (uint16_t)endpts[i]);
    }
    put_be16(out + 10 + n_contours * 2, ins_len);
    size_t p = (size_t)(12 + n_contours * 2);
    if (ins_len > 0) memcpy(out + p, ins, ins_len);
    p += ins_len;
    for (int i = 0; i < n_pts; i++) out[p++] = (uint8_t)(on[i] ? 0x01 : 0x00);
    int16_t prev = 0;
    for (int i = 0; i < n_pts; i++) {
        int16_t d = (int16_t)(x[i] - prev);
        if (d == 0) {
            out[12 + n_contours * 2 + ins_len + i] |= 0x10;
        } else {
            put_be16(out + p, (uint16_t)d);
            p += 2;
        }
        prev = x[i];
    }
    prev = 0;
    for (int i = 0; i < n_pts; i++) {
        int16_t d = (int16_t)(y[i] - prev);
        if (d == 0) {
            out[12 + n_contours * 2 + ins_len + i] |= 0x20;
        } else {
            put_be16(out + p, (uint16_t)d);
            p += 2;
        }
        prev = y[i];
    }
    return (uint32_t)p;
}

static bool apply_gvar_deltas(
    float* dx, float* dy, const int16_t* ox, const int16_t* oy,
    int n_outline, int n_var, const int16_t* endpts, int n_contours,
    const uint8_t* data, uint32_t data_len
) {
    if (data_len < 4) return false;
    uint16_t tvc = be16(data);
    int tuple_n = tvc & 0x0FFF;
    bool share_pts = (tvc & 0x8000) != 0;
    uint16_t data_off = be16(data + 2);
    if (data_off > data_len) return false;

    const uint8_t* hp = data + 4;
    const uint8_t* end = data + data_len;
    const uint8_t* sp = data + data_off;
    uint16_t* shared_pts = work->shared_pts;
    int shared_n = -2;
    if (share_pts) {
        if (!read_packed_points(&sp, end, shared_pts, &shared_n)) return false;
    }

    int16_t* xdel = work->xdel;
    int16_t* ydel = work->ydel;
    uint16_t* pts = work->pts;

    for (int t = 0; t < tuple_n; t++) {
        if (hp + 4 > end) return false;
        uint16_t ti = be16(hp + 2);
        hp += 4;
        float peak = 0.0f, start = 0.0f, endc = 0.0f;
        bool intermediate = (ti & 0x4000) != 0;
        if (ti & 0x8000) {
            if (hp + 2 > end) return false;
            peak = f2dot14((int16_t)be16(hp));
            hp += 2;
        } else {
            int idx = ti & 0x0FFF;
            if (idx >= shared_tuple_count) return false;
            peak = f2dot14(shared_tuple_f2dot14[idx]);
        }
        if (intermediate) {
            if (hp + 4 > end) return false;
            start = f2dot14((int16_t)be16(hp));
            endc = f2dot14((int16_t)be16(hp + 2));
            hp += 4;
        }
        float scalar = tuple_scalar(peak, start, endc, intermediate);
        int pn = -1;
        if (ti & 0x2000) {
            if (!read_packed_points(&sp, end, pts, &pn)) return false;
        } else if (share_pts) {
            pn = shared_n;
            if (pn > 0) memcpy(pts, shared_pts, (size_t)pn * sizeof(pts[0]));
        }
        int delta_n = (pn < 0) ? n_var : pn;
        if (delta_n > TTF_MAX_VAR_PTS) return false;
        if (!read_packed_deltas(&sp, end, delta_n, xdel)) return false;
        if (!read_packed_deltas(&sp, end, delta_n, ydel)) return false;
        if (scalar == 0.0f) continue;

        float* tdx = work->tdx;
        float* tdy = work->tdy;
        uint8_t* setx = work->setx;
        uint8_t* sety = work->sety;
        memset(setx, 0, (size_t)n_outline);
        memset(sety, 0, (size_t)n_outline);
        memset(tdx, 0, sizeof(work->tdx));
        memset(tdy, 0, sizeof(work->tdy));
        if (pn < 0) {
            for (int i = 0; i < n_outline && i < delta_n; i++) {
                tdx[i] = (float)xdel[i] * scalar;
                tdy[i] = (float)ydel[i] * scalar;
                setx[i] = 1;
                sety[i] = 1;
            }
        } else {
            for (int i = 0; i < pn; i++) {
                int pi = pts[i];
                if (pi < n_outline) {
                    tdx[pi] = (float)xdel[i] * scalar;
                    tdy[pi] = (float)ydel[i] * scalar;
                    setx[pi] = 1;
                    sety[pi] = 1;
                }
            }
            for (int i = 0; i < n_outline; i++) {
                if (!setx[i]) tdx[i] = NAN;
                if (!sety[i]) tdy[i] = NAN;
            }
            iup_axis(tdx, ox, n_outline, endpts, n_contours);
            iup_axis(tdy, oy, n_outline, endpts, n_contours);
        }
        for (int i = 0; i < n_outline; i++) {
            dx[i] += tdx[i];
            dy[i] += tdy[i];
        }
        (void)n_var;
    }
    return true;
}

static bool apply_gvar_simple(uint8_t* blob, uint32_t* len, uint32_t cap, int gid) {
    uint32_t a = gvar_glyph_off[gid];
    uint32_t b = gvar_glyph_off[gid + 1];
    if (b <= a || b - a > TTF_GVAR_SLICE_MAX) return true;
    uint8_t* slice = work->slice;
    if (!file_read_at(file_gvar_off + gvar_data_array_off + a, slice, b - a)) {
        return false;
    }

    int16_t* x = work->x;
    int16_t* y = work->y;
    int16_t* endpts = work->endpts;
    uint8_t* on = work->on;
    int n_pts = 0, n_contours = 0;
    const uint8_t* ins = NULL;
    uint16_t ins_len = 0;
    if (!decode_simple_xy(blob, *len, x, y, on, endpts, &n_pts, &n_contours, &ins, &ins_len)) {
        return true;
    }
    int n_var = n_pts + 4;
    float* dx = work->dx;
    float* dy = work->dy;
    memset(dx, 0, sizeof(work->dx));
    memset(dy, 0, sizeof(work->dy));
    if (!apply_gvar_deltas(
            dx, dy, x, y, n_pts, n_var, endpts, n_contours, slice, b - a
        )) {
        return true;
    }
    for (int i = 0; i < n_pts; i++) {
        x[i] = (int16_t)lroundf((float)x[i] + dx[i]);
        y[i] = (int16_t)lroundf((float)y[i] + dy[i]);
    }
    uint32_t encoded = encode_simple_xy(
        blob, cap, x, y, on, endpts, n_pts, n_contours, ins, ins_len
    );
    if (encoded == 0) return false;
    *len = encoded;
    return true;
}

static bool apply_gvar_composite(uint8_t* blob, uint32_t len, int gid) {
    uint32_t a = gvar_glyph_off[gid];
    uint32_t b = gvar_glyph_off[gid + 1];
    if (b <= a || b - a > TTF_GVAR_SLICE_MAX) return true;
    uint8_t* slice = work->slice;
    if (!file_read_at(file_gvar_off + gvar_data_array_off + a, slice, b - a)) {
        return false;
    }

    typedef struct {
        size_t arg_off;
        bool words;
        int16_t x;
        int16_t y;
    } comp_t;
    comp_t comps[16];
    int ncomp = 0;
    size_t p = 10;
    while (p + 4 <= len && ncomp < 16) {
        uint16_t flags = be16(blob + p);
        p += 4;
        comps[ncomp].arg_off = p;
        comps[ncomp].words = (flags & 1) != 0;
        if (flags & 1) {
            if (p + 4 > len) break;
            comps[ncomp].x = (int16_t)be16(blob + p);
            comps[ncomp].y = (int16_t)be16(blob + p + 2);
            p += 4;
        } else {
            if (p + 2 > len) break;
            comps[ncomp].x = (int8_t)blob[p];
            comps[ncomp].y = (int8_t)blob[p + 1];
            p += 2;
        }
        if (flags & (1 << 3)) p += 2;
        else if (flags & (1 << 6)) p += 4;
        else if (flags & (1 << 7)) p += 8;
        ncomp++;
        if ((flags & (1 << 5)) == 0) break;
    }
    if (ncomp == 0) return true;

    // 复合 gvar 点序：4 个幻影点 + 每分量 4 点，前两个是原点 x/y。
    int n_var = 4 + 4 * ncomp;
    const uint8_t* data = slice;
    uint32_t data_len = b - a;
    if (data_len < 4) return true;
    uint16_t tvc = be16(data);
    int tuple_n = tvc & 0x0FFF;
    bool share_pts = (tvc & 0x8000) != 0;
    uint16_t data_off = be16(data + 2);
    if (data_off > data_len) return true;
    const uint8_t* hp = data + 4;
    const uint8_t* end = data + data_len;
    const uint8_t* sp = data + data_off;
    uint16_t* shared_pts = work->shared_pts;
    int shared_n = -2;
    if (share_pts && !read_packed_points(&sp, end, shared_pts, &shared_n)) return true;

    int16_t* xdel = work->xdel;
    int16_t* ydel = work->ydel;
    uint16_t* pts = work->pts;
    float cdx[16] = {0};
    float cdy[16] = {0};

    for (int t = 0; t < tuple_n; t++) {
        if (hp + 4 > end) break;
        uint16_t ti = be16(hp + 2);
        hp += 4;
        float peak = 0.0f, start = 0.0f, endc = 0.0f;
        bool intermediate = (ti & 0x4000) != 0;
        if (ti & 0x8000) {
            if (hp + 2 > end) break;
            peak = f2dot14((int16_t)be16(hp));
            hp += 2;
        } else {
            int idx = ti & 0x0FFF;
            if (idx >= shared_tuple_count) break;
            peak = f2dot14(shared_tuple_f2dot14[idx]);
        }
        if (intermediate) {
            if (hp + 4 > end) break;
            start = f2dot14((int16_t)be16(hp));
            endc = f2dot14((int16_t)be16(hp + 2));
            hp += 4;
        }
        float scalar = tuple_scalar(peak, start, endc, intermediate);
        int pn = -1;
        if (ti & 0x2000) {
            if (!read_packed_points(&sp, end, pts, &pn)) break;
        } else if (share_pts) {
            pn = shared_n;
            if (pn > 0) memcpy(pts, shared_pts, (size_t)pn * sizeof(pts[0]));
        }
        int delta_n = (pn < 0) ? n_var : pn;
        if (delta_n > TTF_MAX_VAR_PTS) break;
        if (!read_packed_deltas(&sp, end, delta_n, xdel)) break;
        if (!read_packed_deltas(&sp, end, delta_n, ydel)) break;
        if (scalar == 0.0f) continue;

        if (pn < 0) {
            for (int i = 0; i < ncomp; i++) {
                int pi = 4 + 4 * i;
                if (pi < delta_n) cdx[i] += (float)xdel[pi] * scalar;
                if (pi + 1 < delta_n) cdy[i] += (float)ydel[pi] * scalar;
            }
        } else {
            for (int i = 0; i < pn; i++) {
                int pi = pts[i];
                if (pi < 4) continue;
                int ci = (pi - 4) / 4;
                int which = (pi - 4) % 4;
                if (ci < 0 || ci >= ncomp) continue;
                if (which == 0) cdx[ci] += (float)xdel[i] * scalar;
                if (which == 1) cdy[ci] += (float)ydel[i] * scalar;
            }
        }
    }

    for (int i = 0; i < ncomp; i++) {
        int16_t nx = (int16_t)lroundf((float)comps[i].x + cdx[i]);
        int16_t ny = (int16_t)lroundf((float)comps[i].y + cdy[i]);
        uint8_t* arg = blob + comps[i].arg_off;
        if (comps[i].words) {
            put_be16(arg, (uint16_t)nx);
            put_be16(arg + 2, (uint16_t)ny);
        } else {
            if (nx < -128) nx = -128;
            if (nx > 127) nx = 127;
            if (ny < -128) ny = -128;
            if (ny > 127) ny = 127;
            arg[0] = (uint8_t)nx;
            arg[1] = (uint8_t)ny;
        }
    }
    return true;
}

static bool ensure_work(void) {
    if (work != NULL) return true;
    work = heap_caps_calloc(1, sizeof(ttf_work_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return work != NULL;
}

static bool apply_gvar_to_blob(uint8_t* blob, uint32_t* len, uint32_t cap, int gid) {
    if (!gvar_ready || current_weight == wght_def || gid < 0 || gid >= num_glyphs) {
        return true;
    }
    if (!ensure_work()) return false;
    if (*len < 2) return true;
    int16_t contours = (int16_t)be16(blob);
    if (contours > 0) return apply_gvar_simple(blob, len, cap, gid);
    if (contours < 0) return apply_gvar_composite(blob, *len, gid);
    return true;
}

static void reset_variation(void) {
    gvar_ready = false;
    heap_caps_free(gvar_glyph_off);
    gvar_glyph_off = NULL;
    file_gvar_off = 0;
    file_gvar_len = 0;
    gvar_data_array_off = 0;
    shared_tuple_count = 0;
    gvar_axis_count = 0;
    wght_min = TTF_WGHT_MIN;
    wght_def = TTF_WGHT_DEF;
    wght_max = TTF_WGHT_MAX;
    current_weight = TTF_WGHT_DEF;
}

static bool load_variation(const uint8_t* header, size_t header_len) {
    reset_variation();
    uint32_t fvar_off = 0, fvar_len = 0;
    uint32_t gvar_off = 0, gvar_len = 0;
    if (!find_sfnt_table(header, header_len, "fvar", &fvar_off, &fvar_len)
        || !find_sfnt_table(header, header_len, "gvar", &gvar_off, &gvar_len)) {
        ESP_LOGW(TAG, "no fvar/gvar, weight locked to default");
        return false;
    }
    file_gvar_len = gvar_len;
    uint8_t fvar[32];
    if (!file_read_at(fvar_off, fvar, sizeof(fvar))) return false;
    uint16_t axis_off = be16(fvar + 4);
    uint16_t axis_n = be16(fvar + 8);
    uint16_t axis_sz = be16(fvar + 10);
    if (axis_n < 1 || axis_sz < 20) return false;
    uint8_t axis[20];
    if (!file_read_at(fvar_off + axis_off, axis, 20)) return false;
    if (memcmp(axis, "wght", 4) != 0) {
        ESP_LOGW(TAG, "first axis is not wght");
    }
    wght_min = (int)lroundf((float)((int32_t)be32(axis + 4)) / 65536.0f);
    wght_def = (int)lroundf((float)((int32_t)be32(axis + 8)) / 65536.0f);
    wght_max = (int)lroundf((float)((int32_t)be32(axis + 12)) / 65536.0f);

    uint8_t gh[20];
    if (!file_read_at(gvar_off, gh, sizeof(gh))) return false;
    gvar_axis_count = be16(gh + 4);
    shared_tuple_count = be16(gh + 6);
    uint32_t shared_off = be32(gh + 8);
    uint16_t gc = be16(gh + 12);
    uint16_t flags = be16(gh + 14);
    gvar_data_array_off = be32(gh + 16);
    const bool gvar_long = (flags & 1u) != 0;
    if (gc != (uint16_t)num_glyphs || gvar_axis_count < 1) {
        ESP_LOGW(TAG, "gvar header mismatch gc=%u flags=%u", gc, flags);
        return false;
    }
    if (shared_tuple_count > 8) shared_tuple_count = 8;
    if (shared_tuple_count > 0) {
        uint8_t st[16];
        if (!file_read_at(gvar_off + shared_off, st, (size_t)shared_tuple_count * 2)) {
            return false;
        }
        for (int i = 0; i < shared_tuple_count; i++) {
            shared_tuple_f2dot14[i] = (int16_t)be16(st + i * 2);
        }
    }
    gvar_glyph_off = heap_caps_malloc(
        (size_t)(num_glyphs + 1) * 4, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT
    );
    if (gvar_glyph_off == NULL) return false;
    // 短偏移是 16 位字偏移（×2）；子集 TTF 常走短格式，源 VF 是长格式。
    const size_t off_bytes = (size_t)(num_glyphs + 1) * (gvar_long ? 4u : 2u);
    if (!file_read_at(gvar_off + 20, gvar_glyph_off, off_bytes)) {
        heap_caps_free(gvar_glyph_off);
        gvar_glyph_off = NULL;
        return false;
    }
    uint8_t* raw = (uint8_t*)gvar_glyph_off;
    if (gvar_long) {
        for (int i = 0; i <= num_glyphs; i++) {
            gvar_glyph_off[i] = be32(raw + (size_t)i * 4);
        }
    } else {
        for (int i = num_glyphs; i >= 0; i--) {
            gvar_glyph_off[i] = (uint32_t)be16(raw + (size_t)i * 2) * 2u;
        }
    }
    file_gvar_off = gvar_off;
    gvar_ready = true;
    current_weight = 400;
    ESP_LOGI(
        TAG, "gvar wght %d..%d def %d, %d shared tuples",
        wght_min, wght_max, wght_def, shared_tuple_count
    );
    return true;
}

// 把当前字形及其复合引用从 SD 填进工作字体的 glyf 窗口，并改写 loca。
static bool pack_glyph_tree(int root_gid) {
    if (root_gid == packed_root && current_weight == packed_weight) {
        return true;
    }
    if (root_gid < 0 || root_gid >= num_glyphs) return true;
    packed_root = -1;

    int tree[TTF_TREE_MAX];
    uint32_t starts[TTF_TREE_MAX];
    int tree_n = 0;
    tree[tree_n++] = root_gid;

    uint8_t* arena = font_data + work_glyf_off;
    uint32_t packed = 0;
    for (int i = 0; i < tree_n; i++) {
        int gid = tree[i];
        uint32_t offset = file_glyph_off(gid);
        uint32_t len = file_glyph_len(gid);
        if (len > TTF_GLYF_ARENA - packed ||
            (s_name_face && (offset > file_glyf_len || len > file_glyf_len - offset))) {
            ESP_LOGE(TAG, "glyf arena overflow gid=%d len=%u", gid, (unsigned)len);
            return false;
        }
        uint8_t* blob = arena + packed;
        if (len > 0
            && !file_read_at(file_glyf_off + offset, blob, len)) {
            return false;
        }
        uint32_t used = len;
        if (len > 0) {
            uint32_t varied = len;
            if (apply_gvar_to_blob(
                    blob, &varied, TTF_GLYF_ARENA - packed, gid
                )) {
                used = varied;
            }
        } else if (tree_n > 1) {
            // 邻接字形共享 loca 槽，为空组件保留可读的零轮廓记录。
            // Adjacent glyphs share a loca slot. Give empty components an explicit empty outline.
            used = 10;
            if (used > TTF_GLYF_ARENA - packed) return false;
            memset(blob, 0, used);
        }
        starts[i] = packed;
        packed += used;
        packed = (packed + 3u) & ~3u;
        if (packed > TTF_GLYF_ARENA) return false;
        set_work_loca(gid + 1, packed);
        if (used >= 2 && !enqueue_composite_children(blob, used, tree, &tree_n)) {
            return false;
        }
    }
    // glyf 窗口按发现顺序填充；相邻 ID 的起点优先于上一个字形的尾偏移。
    // The glyf window follows discovery order. If IDs are adjacent, their true starts take priority.
    for (int i = 0; i < tree_n; ++i) set_work_loca(tree[i], starts[i]);
    packed_root = root_gid;
    packed_weight = current_weight;
    return true;
}

static uint32_t align4(uint32_t v) {
    return (v + 3u) & ~3u;
}

static bool copy_table(
    uint8_t* dst, uint32_t dst_off, uint32_t file_off, uint32_t length
) {
    return file_read_at(file_off, dst + dst_off, length);
}

static uint8_t* build_working_font(const uint8_t* header, size_t header_len) {
    const char* tags[] = { "cmap", "glyf", "head", "hhea", "hmtx", "loca", "maxp" };
    sfnt_table_t src[7];
    for (int i = 0; i < 7; i++) {
        memcpy(src[i].tag, tags[i], 4);
        if (memcmp(tags[i], "glyf", 4) == 0) {
            uint32_t glyf_len = 0;
            if (!find_sfnt_table(header, header_len, "glyf", &file_glyf_off, &glyf_len)) {
                return NULL;
            }
            file_glyf_len = glyf_len;
            src[i].offset = 0;
            src[i].length = TTF_GLYF_ARENA;
            continue;
        }
        if (!find_sfnt_table(
                header, header_len, tags[i], &src[i].offset, &src[i].length
            )) {
            ESP_LOGE(TAG, "missing table %.4s", tags[i]);
            return NULL;
        }
    }

    if (s_name_face && (src[0].length < 4 || src[2].length < 54 ||
                        src[3].length < 36 || src[4].length < 4 || src[6].length < 6))
        return NULL;
    uint32_t cursor = 12 + 7 * 16;
    uint32_t dst_off[7];
    uint32_t total = cursor;
    for (int i = 0; i < 7; i++) {
        if (s_name_face && src[i].length > 1024u * 1024u - total) return NULL;
        dst_off[i] = total;
        total = align4(total + src[i].length);
    }
    if (s_name_face && heap_caps_get_free_size(MALLOC_CAP_SPIRAM) <
        total + src[5].length + 768u * 1024u) return NULL;

    uint8_t* data = heap_caps_calloc(1, total, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (data == NULL) return NULL;

    put_be32(data, 0x00010000);
    put_be16(data + 4, 7);
    put_be16(data + 6, 64);
    put_be16(data + 8, 2);
    put_be16(data + 10, 32);

    for (int i = 0; i < 7; i++) {
        uint8_t* rec = data + 12 + i * 16;
        memcpy(rec, src[i].tag, 4);
        put_be32(rec + 8, dst_off[i]);
        put_be32(rec + 12, src[i].length);
        if (memcmp(src[i].tag, "glyf", 4) == 0) continue;
        if (!copy_table(data, dst_off[i], src[i].offset, src[i].length)) {
            heap_caps_free(data);
            return NULL;
        }
    }

    if (s_name_face) {
        const uint8_t *cmap = data + dst_off[0];
        unsigned records = be16(cmap + 2);
        unsigned glyphs = be16(data + dst_off[6] + 4);
        unsigned metrics = be16(data + dst_off[3] + 34);
        unsigned loca_format = be16(data + dst_off[2] + 50);
        if (records > (src[0].length - 4) / 8 || loca_format > 1 ||
            src[5].length < (glyphs + 1) * (loca_format ? 4u : 2u) ||
            !metrics || metrics > glyphs || src[4].length < 2 * (glyphs + metrics)) {
            heap_caps_free(data);
            return NULL;
        }
        for (unsigned i = 0; i < records; ++i) {
            if (be32(cmap + 8 + 8*i) > src[0].length - 4) {
                heap_caps_free(data);
                return NULL;
            }
        }
    }
    work_loca_off = dst_off[5];
    work_glyf_off = dst_off[1];
    file_loca_len = src[5].length;
    file_loca = heap_caps_malloc(file_loca_len, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (file_loca == NULL) {
        heap_caps_free(data);
        return NULL;
    }
    memcpy(file_loca, data + work_loca_off, file_loca_len);

    uint8_t* head = data + dst_off[2];
    loca_long = be16(head + 50) != 0;
    uint8_t* maxp = data + dst_off[6];
    num_glyphs = be16(maxp + 4);
    return data;
}

static uint32_t decode_utf8(const char** cursor) {
    const uint8_t* p = (const uint8_t*)*cursor;
    if (p[0] == 0) return 0;
    if (p[0] < 0x80) {
        *cursor += 1;
        return p[0];
    }
    if ((p[0] & 0xE0) == 0xC0 && (p[1] & 0xC0) == 0x80) {
        *cursor += 2;
        return ((uint32_t)(p[0] & 0x1F) << 6) | (p[1] & 0x3F);
    }
    if ((p[0] & 0xF0) == 0xE0 && (p[1] & 0xC0) == 0x80 && (p[2] & 0xC0) == 0x80) {
        *cursor += 3;
        return ((uint32_t)(p[0] & 0x0F) << 12)
            | ((uint32_t)(p[1] & 0x3F) << 6)
            | (p[2] & 0x3F);
    }
    if ((p[0] & 0xF8) == 0xF0 && (p[1] & 0xC0) == 0x80
        && (p[2] & 0xC0) == 0x80 && (p[3] & 0xC0) == 0x80) {
        *cursor += 4;
        return ((uint32_t)(p[0] & 0x07) << 18)
            | ((uint32_t)(p[1] & 0x3F) << 12)
            | ((uint32_t)(p[2] & 0x3F) << 6)
            | (p[3] & 0x3F);
    }
    *cursor += 1;
    return 0xFFFD;
}

static int clamp_size(int size) {
    return size == TTF_SIZE_LARGE ? TTF_SIZE_LARGE : TTF_SIZE_SMALL;
}

static int size_to_px(int size) {
    return clamp_size(size) == TTF_SIZE_LARGE ? TTF_PIXEL_LARGE : TTF_PIXEL_SMALL;
}

static int clamp_px(int pixel_height) {
    if (pixel_height < 12) return 12;
    if (pixel_height > 120) return 120;
    return pixel_height;
}

bool ttf_font_set_normalized_sizes(bool enabled) {
    bool previous = s_normalized_sizes;
    s_normalized_sizes = enabled;
    return previous;
}

static bool glyph_vertical_bounds(int codepoint, int *bottom, int *top) {
    int glyph = stbtt_FindGlyphIndex(&font_info, codepoint);
    uint8_t header[10];
    size_t loca_entry = loca_long ? 4 : 2;
    if (glyph <= 0 || (size_t)glyph + 1 >= file_loca_len / loca_entry ||
        file_glyph_len(glyph) < sizeof(header)) return false;
    uint32_t offset = file_glyph_off(glyph);
    if (file_glyf_len < sizeof(header) || offset > file_glyf_len - sizeof(header) ||
        offset > UINT32_MAX - file_glyf_off ||
        !file_read_at(file_glyf_off + offset, header, sizeof(header))) return false;
    *bottom = (int16_t)be16(header + 4);
    *top = (int16_t)be16(header + 8);
    return *top > *bottom;
}

static void calibrate_sizes(ttf_size_calibration_t *calibration) {
    calibration->sampled = true;
    stbtt_fontinfo reference;
    if (!stbtt_InitFont(&reference, builtin_ttf_start, 0)) return;
    float reference_scale = stbtt_ScaleForPixelHeight(&reference, 1);
    float face_scale = stbtt_ScaleForPixelHeight(&font_info, 1);
    if (!(reference_scale > 0 && face_scale > 0) || !isfinite(face_scale)) return;
    int reference_ascent;
    stbtt_GetFontVMetrics(&reference, &reference_ascent, NULL, NULL);
    // 同一组实际轮廓对齐字号。缺少常见汉字时，使用拉丁大写字作为参考。
    // Align matching outlines. Use Latin capitals when the face lacks common Han glyphs.
    static const int samples[][3] = {{0x56fd, 0x7530, 0x6c38}, {'H', 'E', 'N'}};
    for (size_t group = 0; group < sizeof(samples) / sizeof(samples[0]); ++group) {
        int matched = 0, reference_height = 0, face_height = 0;
        int reference_centers = 0, face_centers = 0;
        for (size_t i = 0; i < 3; ++i) {
            int cp = samples[group][i], bottom, top, ref_bottom, ref_top;
            int glyph = stbtt_FindGlyphIndex(&reference, cp);
            if (glyph <= 0 || !stbtt_GetGlyphBox(&reference, glyph, NULL, &ref_bottom, NULL, &ref_top) ||
                ref_top <= ref_bottom || !glyph_vertical_bounds(cp, &bottom, &top)) continue;
            ++matched;
            reference_height += ref_top - ref_bottom;
            face_height += top - bottom;
            reference_centers += ref_top + ref_bottom;
            face_centers += top + bottom;
        }
        if (matched < 2) continue;
        float factor = reference_height * reference_scale / (face_height * face_scale);
        calibration->factor = fminf(4.0f / 3, fmaxf(0.75f, factor));
        calibration->reference_center = (reference_ascent - reference_centers / (2.0f * matched)) * reference_scale;
        calibration->face_center = face_centers * face_scale / (2.0f * matched);
        return;
    }
}

static const ttf_size_calibration_t *active_size_calibration(void) {
    if ((!s_name_face && !s_normalized_sizes) || !font_ready || font_mem == builtin_ttf_start) return NULL;
    ttf_size_calibration_t *calibration = &s_font_context->state_size_calibration;
    if (!calibration->sampled) calibrate_sizes(calibration);
    return calibration->factor > 0 ? calibration : NULL;
}

static int raster_px(int pixel_height) {
    int nominal = clamp_px(pixel_height);
    const ttf_size_calibration_t *calibration = active_size_calibration();
    // 用实际光栅字号作缓存键，让校准与原始字号共用同一套缓存。
    // Key the glyph cache by the raster size so calibrated and raw calls can share it.
    return calibration ? clamp_px((int)(nominal * calibration->factor + 0.5f)) : nominal;
}

/* ---- 字形缓存 / Glyph cache ---- */
static unsigned cache_bucket(uint32_t codepoint, int size) {
    return (unsigned)((codepoint * 33u + (uint32_t)size) % TTF_CACHE_BUCKETS);
}

// 新条目 calloc 后 prev/next 都是 NULL，但并不在链表里。若把「prev==NULL」
// 当成「我就是头」，会把整条 LRU 掐掉，只剩刚插入的那一个；unload / 超限
// 淘汰都只走 LRU，于是旧字形永远留在哈希桶里，换字体后还会被命中。
static void lru_detach(glyph_entry_t* entry) {
    if (entry->lru_prev != NULL) {
        entry->lru_prev->lru_next = entry->lru_next;
    } else if (lru_head == entry) {
        lru_head = entry->lru_next;
    }
    if (entry->lru_next != NULL) {
        entry->lru_next->lru_prev = entry->lru_prev;
    } else if (lru_tail == entry) {
        lru_tail = entry->lru_prev;
    }
    entry->lru_prev = NULL;
    entry->lru_next = NULL;
}

static void lru_touch(glyph_entry_t* entry) {
    if (lru_head == entry) return;
    lru_detach(entry);
    entry->lru_next = lru_head;
    if (lru_head != NULL) lru_head->lru_prev = entry;
    lru_head = entry;
    if (lru_tail == NULL) lru_tail = entry;
}

static void cache_reset(void) {
    size_t n = 0;
    for (unsigned i = 0; i < TTF_CACHE_BUCKETS; i++) {
        glyph_entry_t* entry = cache_buckets[i];
        cache_buckets[i] = NULL;
        while (entry != NULL) {
            glyph_entry_t* next = entry->hash_next;
            heap_caps_free(entry->bitmap);
            heap_caps_free(entry);
            entry = next;
            n++;
        }
    }
    lru_head = NULL;
    lru_tail = NULL;
    cache_bytes = 0;
    if (n > 0) {
        ESP_LOGI(TAG, "glyph cache dropped %u entries", (unsigned)n);
    }
}

static void cache_evict_one(void) {
    glyph_entry_t* victim = lru_tail;
    if (victim == NULL) return;
    lru_detach(victim);

    unsigned bucket = cache_bucket(victim->codepoint, victim->size);
    glyph_entry_t** slot = &cache_buckets[bucket];
    while (*slot != NULL) {
        if (*slot == victim) {
            *slot = victim->hash_next;
            break;
        }
        slot = &(*slot)->hash_next;
    }

    cache_bytes -= victim->bitmap_bytes + sizeof(*victim);
    heap_caps_free(victim->bitmap);
    heap_caps_free(victim);
}

static void cache_reserve(size_t extra) {
    while (lru_tail != NULL && cache_bytes + extra > ttf_cache_budget()) {
        cache_evict_one();
    }
}

int ttf_set_stroke_adjust(int level) {
    int previous = s_stroke_adjust;
    s_stroke_adjust = (level > 0) - (level < 0);
    return previous;
}

static glyph_entry_t* cache_lookup(uint32_t codepoint, int size, int stroke) {
    unsigned bucket = cache_bucket(codepoint, size);
    for (glyph_entry_t* entry = cache_buckets[bucket]; entry != NULL; entry = entry->hash_next) {
        if (entry->codepoint == codepoint && entry->size == (uint8_t)size
            && entry->weight == (uint16_t)current_weight && entry->stroke == stroke) {
            lru_touch(entry);
            return entry;
        }
    }
    return NULL;
}

static unsigned bitmap_coverage(const uint8_t *bitmap, int width, int height, int x, int y) {
    return x >= 0 && x < width && y >= 0 && y < height ? bitmap[y*width+x] : 0;
}

static void adjust_stroke(uint8_t *dst, const uint8_t *src, int width, int height, int pad, int level, int px) {
    const bool heavier = level > 0;
    // Expansion adds ink on transparent pixels as well. Use a gentler step to balance both directions.
    const unsigned strength = heavier ? 36 : px < 36 ? 64 : 84;
    const int stride = width+2*pad;
    for (int y = -pad; y < height+pad; ++y) {
        for (int x = -pad; x < width+pad; ++x) {
            unsigned alpha = bitmap_coverage(src,width,height,x,y);
            const unsigned neighbors[] = {
                bitmap_coverage(src,width,height,x-1,y), bitmap_coverage(src,width,height,x+1,y),
                bitmap_coverage(src,width,height,x,y-1), bitmap_coverage(src,width,height,x,y+1),
            };
            unsigned edge = alpha;
            for (unsigned i = 0; i < 4; ++i)
                if (heavier ? neighbors[i] > edge : neighbors[i] < edge) edge = neighbors[i];
            dst[(y+pad)*stride+x+pad] = (uint8_t)((alpha*(256-strength)+edge*strength+128)/256);
        }
    }
}

static glyph_entry_t* rasterize_glyph(uint32_t codepoint, int pixel_height, int stroke) {
    int gid = stbtt_FindGlyphIndex(&font_info, (int)codepoint);
    if (!pack_glyph_tree(gid)) return NULL;

    float scale = stbtt_ScaleForPixelHeight(&font_info, (float)pixel_height);
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    stbtt_GetGlyphBitmapBox(&font_info, gid, scale, scale, &x0, &y0, &x1, &y1);

    int width = x1 - x0;
    int height = y1 - y0;
    if (width < 0) width = 0;
    if (height < 0) height = 0;
    if (s_name_face && (width > 128 || height > 128)) return NULL;

    size_t bitmap_bytes = (size_t)width * (size_t)height;
    int pad = stroke > 0 && bitmap_bytes ? 1 : 0;
    cache_reserve((pad ? (size_t)(width+2)*(size_t)(height+2) : bitmap_bytes) + sizeof(glyph_entry_t));

    glyph_entry_t* entry = heap_caps_calloc(
        1, sizeof(*entry), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT
    );
    if (entry == NULL) return NULL;

    if (bitmap_bytes > 0) {
        entry->bitmap = heap_caps_malloc(
            bitmap_bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT
        );
        if (entry->bitmap == NULL) {
            heap_caps_free(entry);
            return NULL;
        }
        stbtt_MakeGlyphBitmap(
            &font_info, entry->bitmap, width, height, width, scale, scale, gid
        );
        if (stroke) {
            size_t bytes = (size_t)(width+2*pad)*(size_t)(height+2*pad);
            uint8_t *adjusted = heap_caps_malloc(bytes,MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
            if (adjusted) {
                adjust_stroke(adjusted,entry->bitmap,width,height,pad,stroke,pixel_height);
                heap_caps_free(entry->bitmap);
                entry->bitmap = adjusted;
                bitmap_bytes = bytes;
                width += 2*pad;
                height += 2*pad;
                x0 -= pad;
                y0 -= pad;
            }
        }
    }

    int advance = 0;
    int lsb = 0;
    stbtt_GetGlyphHMetrics(&font_info, gid, &advance, &lsb);

    entry->codepoint = codepoint;
    entry->size = (uint8_t)pixel_height;
    entry->stroke = (int8_t)stroke;
    entry->weight = (uint16_t)current_weight;
    entry->width = (int16_t)width;
    entry->height = (int16_t)height;
    entry->left = (int16_t)x0;
    entry->top = (int16_t)(-y0);
    entry->advance_x = (int16_t)lroundf(advance * scale);
    entry->bitmap_bytes = bitmap_bytes;

    unsigned bucket = cache_bucket(codepoint, pixel_height);
    entry->hash_next = cache_buckets[bucket];
    cache_buckets[bucket] = entry;
    cache_bytes += bitmap_bytes + sizeof(*entry);
    lru_touch(entry);
    return entry;
}

static const glyph_entry_t* get_glyph(uint32_t codepoint, int pixel_height) {
    if (!font_ready) return NULL;
    pixel_height = clamp_px(pixel_height);
    const bool measure = !s_name_face && bench_on;
    if (measure) bench.glyphs++;
    int stroke = s_name_face ? 0 : s_stroke_adjust;
    glyph_entry_t* entry = cache_lookup(codepoint, pixel_height, stroke);
    if (entry != NULL) {
        if (measure) bench.hits++;
        return entry;
    }
    if (measure) bench.misses++;
    int64_t t0 = measure ? esp_timer_get_time() : 0;
    entry = rasterize_glyph(codepoint, pixel_height, stroke);
    if (measure) bench.raster_us += esp_timer_get_time() - t0;
    return entry;
}

static void warm_text_io(int pixel_height, const char* text) {
    if (text == NULL || glyf_ram != NULL) return;
    touch_n = 0;
    const char* cursor = text;
    uint32_t cps[TTF_GATHER_MAX];
    int seen = 0;
    pixel_height = clamp_px(pixel_height);
    while (*cursor != '\0' && seen < TTF_GATHER_MAX) {
        uint32_t cp = decode_utf8(&cursor);
        if (cp == 0) break;
        bool dup = false;
        for (int i = 0; i < seen; i++) {
            if (cps[i] == cp) {
                dup = true;
                break;
            }
        }
        if (dup) continue;
        cps[seen++] = cp;
        if (cache_lookup(cp, pixel_height,s_name_face ? 0 : s_stroke_adjust) != NULL) continue;
        int gid = stbtt_FindGlyphIndex(&font_info, (int)cp);
        if (gid < 0 || gid >= num_glyphs) continue;
        io_touch(file_glyf_off + file_glyph_off(gid), file_glyph_len(gid));
        if (gvar_ready && current_weight != wght_def && gvar_glyph_off != NULL) {
            uint32_t a = gvar_glyph_off[gid];
            uint32_t b = gvar_glyph_off[gid + 1];
            if (b > a) {
                io_touch(file_gvar_off + gvar_data_array_off + a, b - a);
            }
        }
    }
    io_flush_touches();
}

static int measure_width(int pixel_height, const char* text) {
    int width = 0;
    float scale = stbtt_ScaleForPixelHeight(&font_info, (float)pixel_height);
    const char* cursor = text;
    while (*cursor != '\0') {
        uint32_t cp = decode_utf8(&cursor);
        const glyph_entry_t* glyph = cache_lookup(cp, pixel_height,0);
        if (glyph != NULL) {
            width += glyph->advance_x;
        } else {
            // 排版只需字宽；实际绘制时才读取轮廓并生成位图。/ Layout needs advances only; drawing loads outlines and rasterizes.
            int advance = 0, lsb = 0;
            int gid = stbtt_FindGlyphIndex(&font_info, (int)cp);
            stbtt_GetGlyphHMetrics(&font_info, gid, &advance, &lsb);
            width += (int)lroundf(advance * scale);
        }
    }
    return width;
}

bool ttf_font_ready(void) {
    return font_ready;
}
bool ttf_font_has_text(const char *text) {
    if(!text||!font_ready)return false;
    const char *cursor=text;
    while(*cursor){uint32_t cp=decode_utf8(&cursor);if(cp>=32&&!stbtt_FindGlyphIndex(&font_info,(int)cp))return false;}
    return true;
}

static bool face_covers_text(const stbtt_fontinfo *face, unsigned glyphs, const char *sample) {
    while (*sample) {
        unsigned glyph = (unsigned)stbtt_FindGlyphIndex(face, (int)decode_utf8(&sample));
        if (!glyph || glyph >= glyphs) return false;
    }
    return true;
}

// 检查预组合越南语字形。/ Check the precomposed Vietnamese alphabet.
static const char vietnamese_alphabet[] = "ÀÁÂÃÈÉÊÌÍÒÓÔÕÙÚÝàáâãèéêìíòóôõùúý"
    "ĂăĐđĨĩŨũƠơƯưẠạẢảẤấẦầẨẩẪẫẬậẮắẰằẲẳẴẵẶặẸẹẺẻẼẽẾếỀềỂểỄễỆệỈỉỊịỌọỎỏỐốỒồỔổỖỗỘộỚớỜờỞởỠỡỢợỤụỦủỨứỪừỬửỮữỰựỲỳỴỵỶỷỸỹ";

bool ttf_font_has_vietnamese(void) {
    return font_ready && face_covers_text(&font_info, num_glyphs, vietnamese_alphabet);
}

void ttf_set_weight(int wght) {
    current_weight = clamp_weight(wght);
}

int ttf_get_weight(void) {
    return current_weight;
}

int ttf_ascender(int size) {
    return ttf_ascender_px(size_to_px(size));
}

int ttf_ascender_px(int pixel_height) {
    if (!font_ready) return 0;
    pixel_height = clamp_px(pixel_height);
    const ttf_size_calibration_t *calibration = active_size_calibration();
    if (calibration) {
        return (int)lroundf(pixel_height * calibration->reference_center +
                            raster_px(pixel_height) * calibration->face_center);
    }
    return (int)lroundf(
        raw_ascent_units * stbtt_ScaleForPixelHeight(&font_info, (float)pixel_height)
    );
}

void ttf_font_cache_clear(void) {
    cache_reset();
    packed_root = -1;
    packed_weight = -1;
    io_reset();
}

void ttf_bench_begin(void) {
    memset(&bench, 0, sizeof(bench));
    bench_on = true;
    bench_start_us = esp_timer_get_time();
}

void ttf_bench_end(ttf_bench_stats_t* out) {
    bench_on = false;
    bench.total_us = esp_timer_get_time() - bench_start_us;
    if (out != NULL) *out = bench;
}

static void abandon_font_source(void) {
    if (font_fd >= 0) {
        close(font_fd);
        font_fd = -1;
    }
    font_mem = NULL;
    font_mem_len = 0;
}

static void unload_active_font(void) {
    font_ready = false;
    s_font_context->state_size_calibration = (ttf_size_calibration_t){0};
    cache_reset();
    io_unmap();
    io_reset();
    abandon_font_source();
    font_file_pos = UINT32_MAX;
    heap_caps_free(file_loca);
    file_loca = NULL;
    heap_caps_free(font_data);
    font_data = NULL;
    reset_variation();
    packed_root = -1;
    packed_weight = -1;
    num_glyphs = 0;
    file_glyf_off = 0;
    file_glyf_len = 0;
    file_gvar_off = 0;
    file_gvar_len = 0;
    file_loca_len = 0;
    loca_long = false;
    raw_ascent_units = 0;
    memset(&font_info, 0, sizeof(font_info));
    memset(size_metrics, 0, sizeof(size_metrics));
}

// 回收可重建字形，保持双槽字体及字重，供开书和插图内存让路。/ Reclaim rebuildable glyphs without unloading faces or weights.
size_t ttf_font_cache_clear_all(void) {
    ttf_context_t *previous=s_font_context;size_t reclaimed=0;
    for(unsigned i=0;i<2;++i){s_active_context=&s_font_contexts[i];reclaimed+=cache_bytes;cache_reset();}
    s_active_context=previous;return reclaimed;
}
void ttf_font_unload(void){
    name_previews_clear();
    ttf_context_t *previous=s_font_context;
    for(unsigned i=0;i<2;++i){s_active_context=&s_font_contexts[i];unload_active_font();heap_caps_free(io_data);io_data=NULL;heap_caps_free(io_run_buf);io_run_buf=NULL;font_path[0]=0;}
    s_active_context=previous;
}
bool ttf_font_release_path(const char *root) {
    name_previews_clear();
    ttf_context_t *previous = s_font_context;
    size_t n = strlen(root);
    bool active = false;
    for (unsigned i = 0; i < 2; ++i) {
        ttf_context_t *slot = &s_font_contexts[i];
        const char *path = slot->state_font_path;
        if (strncasecmp(path, root, n) || (path[n] && path[n] != '/')) continue;
        s_active_context= slot;
        unload_active_font();
        font_path[0] = 0;
        active |= slot == previous;
    }
    s_active_context= previous;
    return active;
}
static esp_err_t load_opened_font(void) {
#ifdef PICO_HOST_SIMULATOR
    ++ttf_sim_font_loads;
#endif
    font_file_pos = UINT32_MAX;
    io_ensure();
    io_reset();
    io_unmap();

    uint8_t header[12 + 32 * 16];
    if (!file_read_at(0, header, sizeof(header))) {
        abandon_font_source();
        return ESP_FAIL;
    }

    font_data = build_working_font(header, sizeof(header));
    if (font_data == NULL) {
        abandon_font_source();
        ESP_LOGE(TAG, "build working font failed");
        return ESP_ERR_NO_MEM;
    }

    try_map_table(
        file_glyf_off, file_glyf_len, &glyf_ram, &glyf_ram_off, &glyf_ram_len, "glyf"
    );

    load_variation(header, sizeof(header));
    if (gvar_ready && file_gvar_len > 0) {
        try_map_table(
            file_gvar_off, file_gvar_len,
            &gvar_ram, &gvar_ram_off, &gvar_ram_len, "gvar"
        );
    }

    if (!stbtt_InitFont(&font_info, font_data, 0)) {
        io_unmap();
        heap_caps_free(file_loca);
        heap_caps_free(font_data);
        file_loca = NULL;
        font_data = NULL;
        abandon_font_source();
        ESP_LOGE(TAG, "stbtt_InitFont failed");
        return ESP_ERR_INVALID_RESPONSE;
    }

    int raw_ascent = 0, raw_descent = 0, raw_gap = 0;
    stbtt_GetFontVMetrics(&font_info, &raw_ascent, &raw_descent, &raw_gap);
    raw_ascent_units = raw_ascent;
    const int pixel_heights[2] = { TTF_PIXEL_SMALL, TTF_PIXEL_LARGE };
    for (int i = 0; i < 2; i++) {
        size_metrics[i].scale = stbtt_ScaleForPixelHeight(&font_info, (float)pixel_heights[i]);
        size_metrics[i].ascent = (int)lroundf(raw_ascent * size_metrics[i].scale);
    }

    font_ready = true;
    ESP_LOGI(
        TAG, "%s %s, %d glyphs, glyf %u KB%s, gvar %u KB%s, working %u KB",
        glyf_ram != NULL ? "mapped" : "stream",
        font_path, num_glyphs,
        (unsigned)(file_glyf_len / 1024), glyf_ram != NULL ? " ram" : "",
        (unsigned)(file_gvar_len / 1024), gvar_ram != NULL ? " ram" : "",
        (unsigned)((file_loca_len + TTF_GLYF_ARENA) / 1024)
    );
    return ESP_OK;
}

esp_err_t ttf_font_open_builtin(void) {
    unload_active_font();
    if (!ensure_work()) return ESP_ERR_NO_MEM;

    font_mem = builtin_ttf_start;
    font_mem_len = (uint32_t)(builtin_ttf_end - builtin_ttf_start);
    font_fd = -1;
    strlcpy(font_path, TTF_FONT_BUILTIN, sizeof(font_path));
    ESP_LOGI(TAG, "using builtin (%u KB)", (unsigned)(font_mem_len / 1024));
    return load_opened_font();
}

esp_err_t ttf_font_open(const char* path) {
    if (ttf_font_path_is_builtin(path)) {
        return ttf_font_open_builtin();
    }

    char prev[TTF_FONT_PATH_MAX];
    strlcpy(prev, font_path, sizeof(prev));
    bool had = font_ready;
    bool prev_file = had && !ttf_font_path_is_builtin(prev);

    int candidate = open_font_file(path);
    if (candidate < 0) {
        ESP_LOGW(TAG, "TTF missing: %s", path);
        if (had) return ESP_ERR_NOT_FOUND;
        return ttf_font_open_builtin() == ESP_OK ? ESP_ERR_NOT_FOUND : ESP_FAIL;
    }
    if (!ensure_work()) {
        close(candidate);
        return ESP_ERR_NO_MEM;
    }

    unload_active_font();
    font_fd = candidate;
    strlcpy(font_path, path, sizeof(font_path));
    ESP_LOGI(TAG, "using %s", font_path);
    esp_err_t err = load_opened_font();
    if (err != ESP_OK) {
        if (prev_file && strcmp(prev, path) != 0) {
            unload_active_font();
            font_fd = try_open_path(prev);
            if (font_fd >= 0 && load_opened_font() == ESP_OK) return err;
        }
        return ttf_font_open_builtin() == ESP_OK ? err : ESP_FAIL;
    }
    return ESP_OK;
}

esp_err_t ttf_font_select_context(bool system,const char *path){
    const char *resolved=ttf_font_path_is_builtin(path)?TTF_FONT_BUILTIN:path;
    ttf_context_t *previous=s_font_context;
    ttf_context_t *target=&s_font_contexts[system?1:0];
    // 同一路径直接共享阅读槽，不复制文件映射或字形。/ Share the reader face when both settings use the same file.
    if(system&&s_font_contexts[0].state_font_ready&&!strcmp(s_font_contexts[0].state_font_path,resolved))target=&s_font_contexts[0];
    s_active_context=target;
    if(font_ready&&!strcmp(font_path,resolved))return ESP_OK;
    esp_err_t err=ttf_font_open(resolved);
    if(!font_ready)s_active_context=previous;
    return err;
}
static ttf_context_t *preview_face(const char *path) {
    for (unsigned i = 0; i < 2; ++i) {
        ttf_context_t *slot = &s_font_contexts[i];
        if (slot->state_font_ready && !strcmp(slot->state_font_path, path)) return slot;
    }
    return NULL;
}
bool ttf_font_prepare_preview(const char *path) {
    if (!path || !*path || strlen(path) >= TTF_FONT_PATH_MAX) return false;
    if (preview_face(path)) return true;
    ttf_context_t *previous = s_font_context;
    s_active_context= previous == &s_font_contexts[0] ? &s_font_contexts[1] : &s_font_contexts[0];
    bool loaded = ttf_font_open(path) == ESP_OK && !strcmp(font_path, path);
    s_active_context= previous;
    return loaded;
}
bool ttf_font_with_preview(const char *path, void (*draw)(void *), void *ctx) {
    ttf_context_t *face = preview_face(path);
    if (!face) return false;
    ttf_context_t *previous = s_font_context;
    s_active_context= face;
    draw(ctx);
    s_active_context= previous;
    return true;
}
esp_err_t ttf_font_init(void) {
    if (font_ready) return ESP_OK;
    const char* path = app_settings_font_path();
    if (ttf_font_path_is_builtin(path)) {
        return ttf_font_open_builtin();
    }
    esp_err_t err = ttf_font_open(path);
    if (err != ESP_OK && ttf_font_ready()) return ESP_OK;
    return err;
}

void ttf_measure_line(int size, const char* text, int* above, int* below) {
    ttf_measure_line_px(size_to_px(size), text, above, below);
}

void ttf_measure_line_px(
    int pixel_height, const char* text, int* above, int* below
) {
    int previous = ttf_set_stroke_adjust(0);
    int max_above = 0;
    int max_below = 0;
    if (font_ready && text != NULL) {
        pixel_height = raster_px(pixel_height);
        warm_text_io(pixel_height, text);
        const char* cursor = text;
        while (*cursor != '\0') {
            uint32_t cp = decode_utf8(&cursor);
            const glyph_entry_t* glyph = get_glyph(cp, pixel_height);
            if (glyph == NULL) continue;
            if (glyph->top > max_above) max_above = glyph->top;
            int under = (int)glyph->height - glyph->top;
            if (under > max_below) max_below = under;
        }
    }
    if (above != NULL) *above = max_above;
    if (below != NULL) *below = max_below;
    ttf_set_stroke_adjust(previous);
}

int ttf_text_width_px(int pixel_height, const char* text) {
    if (!font_ready || text == NULL) return 0;
    return measure_width(raster_px(pixel_height), text);
}

int ttf_text_left_bearing_px(int pixel_height, const char* text) {
    if (!font_ready || !text || !*text) return 0;
    pixel_height = raster_px(pixel_height);
    const char *cursor = text;
    uint32_t cp = decode_utf8(&cursor);
    const glyph_entry_t *glyph = cache_lookup(cp, pixel_height,0);
    if (glyph) return glyph->left;
    int advance, lsb;
    int gid = stbtt_FindGlyphIndex(&font_info, (int)cp);
    stbtt_GetGlyphHMetrics(&font_info, gid, &advance, &lsb);
    return (int)floorf(lsb * stbtt_ScaleForPixelHeight(&font_info, (float)pixel_height));
}

// 线性抗锯齿的中间灰在这块屏上偏亮。按 TTF_COVER_GAMMA 抬覆盖率，半透明边缘更深。
static uint8_t s_cover[256];

/* ---- 绘制 / Draw ---- */
static void ttf_cover_lut_init(void) {
    static bool ready;
    if (ready) return;
    for (int i = 0; i < 256; i++) {
        float t = (float)i / 255.f;
        int v = (int)(255.f * powf(t, TTF_COVER_GAMMA) + 0.5f);
        if (v < 0) v = 0;
        if (v > 255) v = 255;
        s_cover[i] = (uint8_t)v;
    }
    ready = true;
}

static uint8_t mix_ink(uint8_t alpha, uint8_t fg, uint8_t bg) {
    return (uint8_t)(bg + s_cover[alpha] * ((int)fg - (int)bg) / 255);
}

/* ---- 列表名称预览 / Picker name previews ---- */

#define NAME_PREVIEW_SLOTS 32
#define NAME_PREVIEW_BYTES (192u * 1024u)

typedef struct {
    char path[TTF_FONT_PATH_MAX];
    char label[TTF_FONT_NAME_MAX];
    int px, limit;
} name_preview_key_t;

typedef struct {
    name_preview_key_t key;
    uint8_t *mask;
    int stride, height;
    unsigned used;
} name_preview_t;

static name_preview_t *s_names, s_name_job;
static atomic_bool s_name_busy;
static bool s_name_pending;
static unsigned s_name_revision, s_name_clock;
static size_t s_name_bytes;
static int64_t s_name_idle_since;
#ifndef PICO_HOST_SIMULATOR
static TaskHandle_t s_name_task;
#endif

static bool cmap_subtable_valid(const uint8_t *map, uint32_t left) {
    if (left < 4) return false;
    unsigned format = be16(map);
    if (format == 12 || format == 13) {
        if (left < 16) return false;
        uint32_t length = be32(map + 4);
        return length >= 16 && length <= left && be32(map + 12) <= (length - 16) / 12;
    }
    uint32_t length = be16(map + 2);
    if (length > left || length < 6) return false;
    left = length;
    if (format == 0) return left >= 262;
    if (format == 6) return left >= 10 && be16(map + 8) <= (left - 10) / 2;
    if (format != 4 || left < 16) return false;
    unsigned segments = be16(map + 6) / 2;
    if ((be16(map + 6) & 1) || !segments || segments > (left - 16) / 8) return false;
    unsigned range = 1, selector = 0;
    while (range * 2 <= segments) { range *= 2; ++selector; }
    if (be16(map + 8) != range * 2 || be16(map + 10) != selector ||
        be16(map + 12) != (segments - range) * 2) return false;
    const uint8_t *ends = map + 14, *starts = ends + 2 * segments + 2;
    const uint8_t *offsets = starts + 4 * segments;
    for (unsigned i = 0; i < segments; ++i) {
        unsigned first = be16(starts + 2*i), last = be16(ends + 2*i);
        unsigned at = be16(offsets + 2*i);
        if (first > last || (i && last <= be16(ends + 2*i - 2))) return false;
        if (at && (size_t)(offsets + 2*i - map) + at + 2 * (last - first + 1) > left)
            return false;
    }
    return be16(ends + 2*segments - 2) == 0xffff;
}

static bool name_cmap_valid(const uint8_t *header, size_t header_len) {
    uint32_t offset, length;
    if (!find_sfnt_table(header,header_len,"cmap",&offset,&length)) return false;
    uint32_t cmap = be32(font_data + 20);
    uint32_t map = font_info.index_map;
    return map >= cmap && map - cmap < length &&
           cmap_subtable_valid(font_data + map, length - (map - cmap));
}

static uint8_t probe_coverage(uint8_t *cmap, uint32_t size, unsigned glyphs) {
    if (size < 4 || be16(cmap) != 0 || be16(cmap + 2) > (size - 4) / 8) return 0;
    uint32_t map = 0;
    for (unsigned i = 0; i < be16(cmap + 2); ++i) {
        const uint8_t *entry = cmap + 4 + 8 * i;
        unsigned platform = be16(entry), encoding = be16(entry + 2);
        if (platform == 0 || (platform == 3 && (encoding == 1 || encoding == 10))) map = be32(entry + 4);
    }
    if (map < 4 || map >= size || !cmap_subtable_valid(cmap + map, size - map)) return 0;
    stbtt_fontinfo face = {.data = cmap, .index_map = (int)map};
    for (int cp = 32; cp <= 126; ++cp) {
        unsigned glyph = (unsigned)stbtt_FindGlyphIndex(&face, cp);
        if (!glyph || glyph >= glyphs) return 0;
    }
    uint8_t coverage = TTF_COVERAGE_LATIN;
    if (face_covers_text(&face, glyphs, "中文大小上下左右年月日文章人天地、。，"))
        coverage |= TTF_COVERAGE_CHINESE;
    if (face_covers_text(&face, glyphs, vietnamese_alphabet))
        coverage |= TTF_COVERAGE_VIETNAMESE;
    return coverage;
}

static bool coverage_read(int fd, uint32_t offset, void *data, size_t size) {
    if (lseek(fd, (off_t)offset, SEEK_SET) != (off_t)offset) return false;
    uint8_t *out = data;
    while (size) {
        ssize_t count = read(fd, out, size);
        if (count <= 0) return false;
        out += count;
        size -= (size_t)count;
    }
    return true;
}

uint8_t ttf_font_path_coverage(const char *path) {
    if (ttf_font_path_is_builtin(path)) return TTF_COVERAGE_LATIN | TTF_COVERAGE_CHINESE | TTF_COVERAGE_VIETNAMESE;
    int fd = open(path, O_RDONLY);
    if (fd < 0) return 0;
    uint8_t header[12 + 32 * 16], maxp[6];
    uint32_t start, size, maxp_start, maxp_size;
    struct stat st;
    uint8_t coverage = 0;
    if (!fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size >= (off_t)sizeof(header) &&
        coverage_read(fd, 0, header, sizeof(header)) &&
        (be32(header) == 0x00010000 || be32(header) == 0x74727565) &&
        find_sfnt_table(header, sizeof(header), "cmap", &start, &size) &&
        size >= 4 && size <= 512u * 1024u && (uint64_t)start + size <= (uint64_t)st.st_size &&
        find_sfnt_table(header, sizeof(header), "maxp", &maxp_start, &maxp_size) &&
        maxp_size >= sizeof(maxp) && (uint64_t)maxp_start + sizeof(maxp) <= (uint64_t)st.st_size &&
        coverage_read(fd, maxp_start, maxp, sizeof(maxp))) {
        uint8_t *cmap = heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (cmap && coverage_read(fd, start, cmap, size))
            coverage = probe_coverage(cmap, size, be16(maxp + 4));
        free(cmap);
    }
    close(fd);
    return coverage;
}

// 列表会自动接触未选中的字体；光栅化前检查实际用到的轮廓。/ The picker opens unselected faces, so validate the outlines it actually uses.
static bool name_outline_valid(int glyph, unsigned depth, unsigned *budget) {
    if (glyph <= 0 || glyph >= num_glyphs || depth >= 8 || !*budget) return false;
    --*budget;
    uint32_t len = file_glyph_len(glyph);
    if (!len) return true;
    int at = stbtt__GetGlyfOffset(&font_info, glyph);
    if (at < (int)work_glyf_off || len < 10 ||
        (uint32_t)at - work_glyf_off > TTF_GLYF_ARENA - len) return false;
    const uint8_t *blob = font_data + at;
    int contours = (int16_t)be16(blob);
    size_t pos = 10;
    if (!contours) return true;
    if (contours < 0) {
        unsigned flags;
        do {
            if (pos + 4 > len) return false;
            flags = be16(blob + pos);
            int child = be16(blob + pos + 2);
            pos += 4 + (flags & 1 ? 4 : 2);
            pos += flags & 8 ? 2 : flags & 64 ? 4 : flags & 128 ? 8 : 0;
            if (!(flags & 2) || pos > len || !name_outline_valid(child, depth + 1, budget))
                return false;
        } while (flags & 32);
        return true;
    }
    if (contours > 64 || pos + (size_t)contours * 2 + 2 > len) return false;
    int points = 0, last_contour_points = 0;
    for (int i = 0; i < contours; ++i, pos += 2) {
        int end = be16(blob + pos);
        if (end < points || end >= TTF_MAX_PTS) return false;
        last_contour_points = end + 1 - points;
        points = end + 1;
    }
    pos += 2 + be16(blob + pos);
    unsigned coordinates = 0;
    while (points > 0) {
        if (pos >= len) return false;
        unsigned flags = blob[pos++], repeat = 1;
        if (flags & 8) {
            if (pos >= len) return false;
            repeat += blob[pos++];
        }
        if (repeat > (unsigned)points ||
            (last_contour_points == 1 && repeat == (unsigned)points && !(flags & 1))) return false;
        coordinates += repeat * ((flags & 2 ? 1 : flags & 16 ? 0 : 2) +
                                 (flags & 4 ? 1 : flags & 32 ? 0 : 2));
        points -= (int)repeat;
    }
    return pos + coordinates <= len;
}

static void name_preview_raster(name_preview_t *preview) {
    const name_preview_key_t *key = &preview->key;
    uint8_t header[12 + 32 * 16];
    struct stat info;
    font_fd = open(key->path, O_RDONLY);
    if (font_fd < 0 || fstat(font_fd, &info) != 0 || !S_ISREG(info.st_mode) ||
        !file_read_at(0, header, sizeof(header))) return;
    unsigned tables = be16(header + 4);
    uint32_t format = be32(header);
    if ((format != 0x00010000 && format != 0x74727565) || tables > 32) return;
    for (unsigned i = 0; i < tables; ++i) {
        const uint8_t *record = header + 12 + 16*i;
        uint64_t end = (uint64_t)be32(record + 8) + be32(record + 12);
        if (end > (uint64_t)info.st_size || end > UINT32_MAX)
            return;
    }
    font_data = build_working_font(header, sizeof(header));
    if (!font_data || !stbtt_InitFont(&font_info,font_data,0) ||
        !name_cmap_valid(header,sizeof(header))) return;
    int descent;
    stbtt_GetFontVMetrics(&font_info, &raw_ascent_units, &descent, NULL);
    if (raw_ascent_units - descent < 64) return;
    font_ready = true;
    int px = raster_px(key->px);
    const char *cursor = key->label;
    while (*cursor) {
        int gid = stbtt_FindGlyphIndex(&font_info,(int)decode_utf8(&cursor));
        if (gid <= 0 || gid >= num_glyphs) return;
    }
    int width = measure_width(px, key->label) + 8;
    if (width > key->limit) width = key->limit;
    if (width <= 0) return;
    int height = key->px * 2 + 16, stride = (width + 1) / 2;
    uint8_t *mask = heap_caps_calloc((size_t)stride, height, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!mask) return;
    const char *label = key->label;
    int x = 0, top = height, bottom = 0;
    while (*label && x < width) {
        if (atomic_load_explicit(&s_name_cancel,memory_order_relaxed)) break;
        uint32_t cp = decode_utf8(&label);
        int gid = stbtt_FindGlyphIndex(&font_info,(int)cp);
        unsigned components = 48;
        if (!pack_glyph_tree(gid) || !name_outline_valid(gid,0,&components)) break;
        const glyph_entry_t *glyph = get_glyph(cp,px);
        if (!glyph) break;
        if (x && x + glyph->advance_x > key->limit) {
            label = "";
            break;
        }
        for (int y = 0; y < glyph->height; ++y) {
            int yy = height / 2 + key->px / 4 - glyph->top + y;
            if (yy < 0 || yy >= height) continue;
            for (int xx = 0; xx < glyph->width; ++xx) {
                int target = x + glyph->left + xx;
                if (target < 0 || target >= width) continue;
                unsigned alpha = s_cover[glyph->bitmap[y*glyph->width+xx]] >> 4;
                if (!alpha) continue;
                unsigned shift = (target & 1) * 4;
                uint8_t *cell = &mask[yy*stride+target/2];
                if (alpha > ((*cell >> shift) & 15))
                    *cell = (uint8_t)((*cell & ~(15u << shift)) | (alpha << shift));
                if (yy < top) top = yy;
                if (yy >= bottom) bottom = yy + 1;
            }
        }
        x += glyph->advance_x;
    }
    if ((*label && x < width) || !bottom || bottom-top > key->px + 12 ||
        atomic_load_explicit(&s_name_cancel,memory_order_relaxed)) {
        heap_caps_free(mask);
        return;
    }
    if (top) memmove(mask, mask + top * stride, (size_t)(bottom-top) * stride);
    uint8_t *cropped = heap_caps_realloc(mask,(size_t)(bottom-top)*stride,MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!cropped) { heap_caps_free(mask); return; }
    preview->mask = cropped;
    preview->stride = stride;
    preview->height = bottom - top;
}

static void name_preview_work(void) {
    ttf_context_t *face = heap_caps_calloc(1,sizeof(*face),MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (face && !atomic_load_explicit(&s_name_cancel,memory_order_relaxed)) {
        face->state_font_fd = -1;
        face->state_font_file_pos = UINT32_MAX;
        face->state_packed_root = -1;
        s_name_face = face;
        name_preview_raster(&s_name_job);
        unload_active_font();
        s_name_face = NULL;
    }
    heap_caps_free(face);
    atomic_store_explicit(&s_name_busy,false,memory_order_release);
}

#ifndef PICO_HOST_SIMULATOR
static void name_preview_worker(void *arg) {
    (void)arg;
    for (;;) {
        ulTaskNotifyTake(pdTRUE,portMAX_DELAY);
        name_preview_work();
    }
}
#endif

static void name_preview_evict(name_preview_t *entry) {
    s_name_bytes -= (size_t)entry->stride * entry->height;
    heap_caps_free(entry->mask);
    *entry = (name_preview_t){0};
}

static void name_preview_collect(void) {
    if (!s_name_pending || atomic_load_explicit(&s_name_busy,memory_order_acquire)) return;
    s_name_pending = false;
    if (atomic_load_explicit(&s_name_cancel,memory_order_relaxed)) {
        heap_caps_free(s_name_job.mask);
        return;
    }
    size_t bytes = (size_t)s_name_job.stride * s_name_job.height;
    if (bytes > NAME_PREVIEW_BYTES) {
        heap_caps_free(s_name_job.mask);
        s_name_job.mask = NULL;
        s_name_job.stride = s_name_job.height = 0;
        bytes = 0;
    }
    // 内存不足时只淘汰占用像素内存的项；空槽和纯文字回退腾不出空间。
    // Enforce the byte limit by evicting masks; empty slots and text fallbacks free no bytes.
    while (s_name_bytes > NAME_PREVIEW_BYTES - bytes) {
        name_preview_t *oldest = NULL;
        for (size_t i = 0; i < NAME_PREVIEW_SLOTS; ++i) {
            name_preview_t *item = &s_names[i];
            if (item->mask && (!oldest || item->used < oldest->used)) oldest = item;
        }
        if (!oldest) { heap_caps_free(s_name_job.mask); return; }
        name_preview_evict(oldest);
    }
    // 内存足够后再找槽位，优先使用空槽。/ Pick a slot after making room, preferring an empty one.
    name_preview_t *entry = &s_names[0];
    for (size_t i = 1; i < NAME_PREVIEW_SLOTS; ++i)
        if (s_names[i].used < entry->used) entry = &s_names[i];
    name_preview_evict(entry);
    *entry = s_name_job;
    entry->used = ++s_name_clock;
    s_name_bytes += bytes;
}

static name_preview_t *name_preview_find(const ttf_font_item_t *item,const char *label,int px,int width) {
    if (!s_names) return NULL;
    for (size_t i = 0; i < NAME_PREVIEW_SLOTS; ++i) {
        name_preview_t *entry = &s_names[i];
        if (entry->used && entry->key.px == px && entry->key.limit == width &&
            !strcmp(entry->key.path,item->path) && !strcmp(entry->key.label,label)) return entry;
    }
    return NULL;
}

bool ttf_name_preview_request(const ttf_font_item_t *item, const char *label, int px, int width) {
    if (!s_names) {
        s_names = heap_caps_calloc(NAME_PREVIEW_SLOTS,sizeof(*s_names),MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!s_names) return true;
    }
    name_preview_collect();
    name_preview_t *entry = name_preview_find(item,label,px,width);
    if (entry) { entry->used = ++s_name_clock; return true; }
    if (s_name_pending) return false;
#ifndef PICO_HOST_SIMULATOR
    if (!s_name_task &&
        xTaskCreatePinnedToCore(name_preview_worker,"font_name",6144,NULL,1,&s_name_task,1) != pdPASS)
        return true;
#endif
    ttf_cover_lut_init();
    s_name_job = (name_preview_t){.key = {.px = px,.limit = width}};
    strlcpy(s_name_job.key.path,item->path,sizeof(s_name_job.key.path));
    strlcpy(s_name_job.key.label,label,sizeof(s_name_job.key.label));
    s_name_pending = true;
    atomic_store_explicit(&s_name_cancel,false,memory_order_relaxed);
    atomic_store_explicit(&s_name_busy,true,memory_order_release);
#ifdef PICO_HOST_SIMULATOR
    name_preview_work();
#else
    xTaskNotifyGive(s_name_task);
#endif
    return false;
}

bool ttf_name_preview_draw(uint8_t *fb, const ttf_font_item_t *item, const char *label,
                           int px, EpdRect area, uint8_t background, bool replace) {
    name_preview_t *entry = name_preview_find(item,label,px,area.width);
    if (!entry || !entry->mask) return false;
    if (replace) epd_fill_rect(area,background,fb);
    int top = area.y + (area.height - entry->height) / 2;
    for (int y = 0; y < entry->height; ++y) {
        int yy = top + y;
        if (yy < area.y || yy >= area.y + area.height) continue;
        for (int x = 0; x < area.width && x < entry->stride * 2; ++x) {
            unsigned alpha = (entry->mask[y*entry->stride+x/2] >> ((x&1)*4)) & 15;
            if (alpha) epd_draw_pixel(area.x+x, yy, (uint8_t)(background*(15-alpha)/15) & 0xf0, fb);
        }
    }
    return true;
}

bool ttf_name_preview_idle(int64_t now_ms, bool input) {
    if (input) s_name_idle_since = 0;
    else if (!s_name_idle_since) s_name_idle_since = now_ms;
    return !input && now_ms - s_name_idle_since >= 350;
}

void ttf_name_preview_pause(void) {
    s_name_idle_since = 0;
    if (s_name_pending) atomic_store_explicit(&s_name_cancel,true,memory_order_relaxed);
}

void ttf_name_preview_stop(void) {
    ttf_name_preview_pause();
    while (atomic_load_explicit(&s_name_busy,memory_order_acquire)) vTaskDelay(1);
    name_preview_collect();
}

static void name_previews_clear(void) {
    ttf_name_preview_stop();
    if (!s_names) return;
    for (size_t i = 0; i < NAME_PREVIEW_SLOTS; ++i) name_preview_evict(&s_names[i]);
    heap_caps_free(s_names);
    s_names = NULL;
}

void ttf_name_preview_revision(unsigned revision) {
    if (revision == s_name_revision) return;
    s_name_revision = revision;
    ttf_name_preview_pause();
    if (s_names)
        for (size_t i = 0; i < NAME_PREVIEW_SLOTS; ++i) name_preview_evict(&s_names[i]);
}

void ttf_draw_text(
    uint8_t* framebuffer, int x, int y, int size, const char* text,
    enum EpdFontFlags align, uint8_t fg, uint8_t bg
) {
    ttf_draw_text_px(framebuffer, x, y, size_to_px(size), text, align, fg, bg);
}

void ttf_draw_text_px(
    uint8_t* framebuffer, int x, int y, int pixel_height, const char* text,
    enum EpdFontFlags align, uint8_t fg, uint8_t bg
) {
    if (!font_ready || framebuffer == NULL || text == NULL) return;
    ttf_cover_lut_init();
    pixel_height = raster_px(pixel_height);
    warm_text_io(pixel_height, text);

    int cursor_x = x;
    if (align & EPD_DRAW_ALIGN_CENTER) {
        cursor_x = x - measure_width(pixel_height, text) / 2;
    } else if (align & EPD_DRAW_ALIGN_RIGHT) {
        cursor_x = x - measure_width(pixel_height, text);
    }

    const char* cursor = text;
    while (*cursor != '\0') {
        uint32_t cp = decode_utf8(&cursor);
        const glyph_entry_t* glyph = get_glyph(cp, pixel_height);
        if (glyph == NULL) continue;

        if (glyph->bitmap != NULL) {
            for (int gy = 0; gy < glyph->height; gy++) {
                int yy = y - glyph->top + gy;
                for (int gx = 0; gx < glyph->width; gx++) {
                    uint8_t alpha = glyph->bitmap[gy * glyph->width + gx];
                    if (alpha == 0) continue;
                    epd_draw_pixel(
                        cursor_x + glyph->left + gx, yy, mix_ink(alpha, fg, bg) << 4, framebuffer
                    );
                }
            }
        }
        cursor_x += glyph->advance_x;
    }
}

void ttf_draw_text_px_spaced(
    uint8_t* framebuffer, int x, int y, int pixel_height, const char* text,
    int tracking_px, uint8_t fg, uint8_t bg
) {
    if (!tracking_px) {
        ttf_draw_text_px(framebuffer, x, y, pixel_height, text, EPD_DRAW_ALIGN_LEFT, fg, bg);
        return;
    }
    if (!font_ready || framebuffer == NULL || text == NULL) return;
    ttf_cover_lut_init();
    pixel_height = raster_px(pixel_height);
    warm_text_io(pixel_height, text);
    int cursor_x = x;
    const char* cursor = text;
    while (*cursor != '\0') {
        uint32_t cp = decode_utf8(&cursor);
        const glyph_entry_t* glyph = get_glyph(cp, pixel_height);
        if (glyph == NULL) continue;
        if (glyph->bitmap != NULL) {
            for (int gy = 0; gy < glyph->height; gy++) {
                int yy = y - glyph->top + gy;
                for (int gx = 0; gx < glyph->width; gx++) {
                    uint8_t alpha = glyph->bitmap[gy * glyph->width + gx];
                    if (alpha == 0) continue;
                    epd_draw_pixel(cursor_x + glyph->left + gx, yy,
                                   mix_ink(alpha, fg, bg) << 4, framebuffer);
                }
            }
        }
        cursor_x += glyph->advance_x;
        if (*cursor) cursor_x += tracking_px;
    }
}

typedef struct {
    int quotient, remainder;
    bool compress, active, word_spaces;
} text_fit_t;

static text_fit_t text_fit(int px, int requested_px, const char *text, int tracking,
                           int target_width, bool word_spaces) {
    int glyph_count = 0, stretchable = 0;
    const char* cursor = text;
    uint32_t previous = 0;
    while (*cursor) {
        uint32_t cp = decode_utf8(&cursor);
        if (glyph_count && ttf_justify_gap(previous, cp, word_spaces)) ++stretchable;
        previous = cp;
        ++glyph_count;
    }
    int gaps = glyph_count - 1;
    int natural = measure_width(px, text) + tracking * gaps;
    int delta = target_width - natural;
    bool compress = delta < 0;
    int adjustable = compress ? gaps : stretchable;
    if (!ttf_justify_fits(delta, adjustable, requested_px, word_spaces)) return (text_fit_t){0};
    return (text_fit_t){delta / adjustable, delta % adjustable, compress, true, word_spaces};
}

static int fitted_gap(text_fit_t fit, uint32_t cp, uint32_t next, int *adjusted) {
    if (!fit.active || (!fit.compress && !ttf_justify_gap(cp, next, fit.word_spaces))) return 0;
    int step = fit.quotient;
    if (fit.remainder > 0 && *adjusted < fit.remainder) ++step;
    if (fit.remainder < 0 && *adjusted < -fit.remainder) --step;
    ++*adjusted;
    return step;
}

bool ttf_text_range_px(int px, const char *text, int tracking, int target, bool word_spaces,
                       size_t start, size_t end, int *first, int *last, int *ink_bottom) {
    if (!font_ready || !text || !first || !last || start >= end) return false;
    int requested_px = px;
    px = raster_px(px);
    text_fit_t fit = target ? text_fit(px, requested_px, text, tracking, target, word_spaces) : (text_fit_t){0};
    const char *cursor = text;
    float scale = stbtt_ScaleForPixelHeight(&font_info, (float)px);
    int offset = 0, adjusted = 0;
    bool found_start = false, found_ink = false;
    if (ink_bottom) *ink_bottom = 0;
    while (*cursor) {
        size_t at = (size_t)(cursor - text);
        if (at == start) { *first = offset; found_start = true; }
        if (at >= end) return found_start && at == end;
        uint32_t cp = decode_utf8(&cursor);
        const glyph_entry_t *glyph = cache_lookup(cp, px,0);
        int advance = 0;
        int bottom = 0;
        bool has_ink = false;
        if (glyph) {
            advance = glyph->advance_x;
            if (glyph->bitmap) {
                bottom = glyph->height - glyph->top;
                has_ink = true;
            }
        } else {
            int index = stbtt_FindGlyphIndex(&font_info, (int)cp);
            stbtt_GetGlyphHMetrics(&font_info, index, &advance, NULL);
            advance = (int)lroundf(advance * scale);
            if (ink_bottom && found_start) {
                int top;
                stbtt_GetGlyphBitmapBox(&font_info, index, scale, scale, NULL, &top, NULL, &bottom);
                has_ink = top < bottom;
            }
        }
        if (ink_bottom && found_start && has_ink && (!found_ink || bottom > *ink_bottom)) {
            *ink_bottom = bottom;
            found_ink = true;
        }
        offset += advance;
        *last = offset;
        if (*cursor) {
            const char *peek = cursor;
            offset += tracking + fitted_gap(fit, cp, decode_utf8(&peek), &adjusted);
        }
    }
    return found_start && (size_t)(cursor - text) == end;
}

void ttf_draw_text_px_fitted(
    uint8_t* framebuffer, int x, int y, int pixel_height, const char* text,
    int tracking_px, int target_width, bool word_spaces, uint8_t fg, uint8_t bg
) {
    if (!font_ready || !framebuffer || !text || !*text) return;
    ttf_cover_lut_init();
    int requested_px = pixel_height;
    pixel_height = raster_px(pixel_height);
    warm_text_io(pixel_height, text);
    text_fit_t fit = text_fit(pixel_height, requested_px, text, tracking_px, target_width, word_spaces);
    if (!fit.active) {
        ttf_draw_text_px_spaced(framebuffer, x, y, requested_px, text, tracking_px, fg, bg);
        return;
    }
    const char *cursor = text;
    int adjusted = 0, cursor_x = x;
    while (*cursor) {
        uint32_t cp = decode_utf8(&cursor);
        const glyph_entry_t* glyph = get_glyph(cp, pixel_height);
        if (glyph && glyph->bitmap) {
            for (int gy = 0; gy < glyph->height; ++gy) {
                int yy = y - glyph->top + gy;
                for (int gx = 0; gx < glyph->width; ++gx) {
                    uint8_t alpha = glyph->bitmap[gy * glyph->width + gx];
                    if (alpha) epd_draw_pixel(cursor_x + glyph->left + gx, yy,
                                              mix_ink(alpha, fg, bg) << 4, framebuffer);
                }
            }
        }
        if (glyph) cursor_x += glyph->advance_x;
        if (*cursor) {
            const char* peek = cursor;
            uint32_t next = decode_utf8(&peek);
            cursor_x += tracking_px + fitted_gap(fit, cp, next, &adjusted);
        }
    }
}

void ttf_draw_text_px_bw(
    uint8_t* framebuffer, int x, int y, int pixel_height, const char* text,
    enum EpdFontFlags align, uint8_t fg, uint8_t bg
) {
    if (!font_ready || framebuffer == NULL || text == NULL) return;
    pixel_height = raster_px(pixel_height);
    warm_text_io(pixel_height, text);

    int cursor_x = x;
    if (align & EPD_DRAW_ALIGN_CENTER) {
        cursor_x = x - measure_width(pixel_height, text) / 2;
    } else if (align & EPD_DRAW_ALIGN_RIGHT) {
        cursor_x = x - measure_width(pixel_height, text);
    }

    const char* cursor = text;
    while (*cursor != '\0') {
        uint32_t cp = decode_utf8(&cursor);
        const glyph_entry_t* glyph = get_glyph(cp, pixel_height);
        if (glyph == NULL) continue;

        if (glyph->bitmap != NULL) {
            for (int gy = 0; gy < glyph->height; gy++) {
                int yy = y - glyph->top + gy;
                for (int gx = 0; gx < glyph->width; gx++) {
                    uint8_t alpha = glyph->bitmap[gy * glyph->width + gx];
                    uint8_t ink = alpha >= 128 ? fg : bg;
                    if (ink == bg) continue;
                    epd_draw_pixel(cursor_x + glyph->left + gx, yy, ink << 4, framebuffer);
                }
            }
        }
        cursor_x += glyph->advance_x;
    }
}

// 逐行最大覆盖率加粗和轻度倾斜，复用原字形缓存，无需完整的粗体/斜体字体副本。
// Dilate row coverage and shear gently, reusing the base glyph cache without full bold/italic font copies.
static int styled_extra(int px, unsigned flags) {
    return ((flags & 1) ? (px / 32 > 0 ? px / 32 : 1) : 0) + ((flags & 2) ? px / 5 : 0);
}
int ttf_text_width_styled_px(int px, const char *text, unsigned flags) {
    if (!font_ready || !text) return 0;
    px = raster_px(px);
    int width = measure_width(px, text);
    const char *at = text;
    while (*at) { decode_utf8(&at); width += styled_extra(px, flags); }
    return width;
}
static inline uint8_t bold_coverage(const uint8_t *row, int x, int width, int spread) {
    uint8_t alpha = 0;
    for (int k = 0; k <= spread; ++k) {
        int source = x - k;
        if (source >= 0 && source < width && row[source] > alpha) alpha = row[source];
    }
    return alpha;
}
static void draw_styled_bitmap(uint8_t *fb, int x, int baseline, int px, const glyph_entry_t *g,
                                unsigned flags, uint8_t fg, uint8_t bg) {
    int bold = styled_extra(px, flags & 1);
    for (int gy = 0; gy < g->height; ++gy) {
        int dy = g->top - gy;
        int shift = (flags & 2) && dy > 0 ? dy / 5 : 0;
        const uint8_t *row = g->bitmap + gy * g->width;
        for (int gx = 0; gx < g->width + bold; ++gx) {
            uint8_t alpha = bold_coverage(row, gx, g->width, bold);
            if (!alpha) continue;
            int xx = x + g->left + gx + shift, yy = baseline - g->top + gy;
            int rx = xx, ry = yy;
            switch (epd_get_rotation()) {
                case EPD_ROT_PORTRAIT: rx = epd_width()-yy-1; ry = xx; break;
                case EPD_ROT_INVERTED_LANDSCAPE: rx = epd_width()-xx-1; ry = epd_height()-yy-1; break;
                case EPD_ROT_INVERTED_PORTRAIT: rx = yy; ry = epd_height()-xx-1; break;
                default: break;
            }
            if (rx < 0 || ry < 0 || rx >= epd_width() || ry >= epd_height()) continue;
            uint8_t color = mix_ink(alpha, fg, bg);
            uint8_t previous = epd_get_pixel(rx, ry, epd_width(), epd_height(), fb) >> 4;
            if (color < previous) epd_draw_pixel(xx, yy, color << 4, fb);
        }
    }
}
void ttf_draw_glyph_styled_px(uint8_t *fb, int x, int baseline, int px,
                              const char *text, unsigned flags, uint8_t fg, uint8_t bg) {
    if (!font_ready || !fb || !text || !*text) return;
    px = raster_px(px);
    ttf_cover_lut_init();
    const glyph_entry_t *g = get_glyph(decode_utf8(&text), px);
    if (g && g->bitmap) draw_styled_bitmap(fb, x, baseline, px, g, flags, fg, bg);
}
void ttf_draw_text_styled_px(uint8_t *fb, int x, int baseline, int px, const char *text,
                             unsigned flags, uint8_t fg, uint8_t bg) {
    if (!font_ready || !fb || !text || !*text) return;
    px = raster_px(px);
    ttf_cover_lut_init();
    warm_text_io(px, text);
    int extra = styled_extra(px, flags);
    while (*text) {
        const glyph_entry_t *g = get_glyph(decode_utf8(&text), px);
        if (!g) continue;
        if (g->bitmap) draw_styled_bitmap(fb, x, baseline, px, g, flags, fg, bg);
        x += g->advance_x + extra;
    }
}

int ttf_vertical_advance_px(int px, uint32_t cp) {
    if (cp == ' ' || cp == '\t') return px / 2;
    if ((cp >= '0' && cp <= '9') || (cp >= 'A' && cp <= 'Z') ||
        (cp >= 'a' && cp <= 'z')) return px * 3 / 4;
    return px;
}

static uint32_t vertical_form(uint32_t cp) {
    switch (cp) {
        case '(': case 0xff08: return 0xfe35;
        case ')': case 0xff09: return 0xfe36;
        case '[': case 0xff3b: return 0xfe47;
        case ']': case 0xff3d: return 0xfe48;
        case 0x3008: return 0xfe3f;
        case 0x3009: return 0xfe40;
        case 0x300a: return 0xfe3d;
        case 0x300b: return 0xfe3e;
        case 0x300c: case 0x201c: return 0xfe41;
        case 0x300d: case 0x201d: return 0xfe42;
        case 0x300e: case 0x2018: return 0xfe43;
        case 0x300f: case 0x2019: return 0xfe44;
        case 0x2026: return 0xfe19;
        case 0x2014: return 0xfe31;
        default: return 0;
    }
}

static void draw_vertical_text(uint8_t *fb, int center_x, int top, int height, int px,
                                const char *text, int tracking, bool bold) {
    if (!fb || !text || !font_ready) return;
    // 深睡续读的第一帧可能直接画竖排；不要依赖横排先初始化灰阶表。
    // A cold resume can draw vertical text first; initialize coverage without a prior horizontal draw.
    ttf_cover_lut_init();
    int bottom = top + height;
    while (*text && top < bottom) {
        uint32_t cp = decode_utf8(&text);
        int advance = ttf_vertical_advance_px(px, cp);
        if (advance > bottom - top) break;
        int size = raster_px(advance);
        uint32_t form = vertical_form(cp);
        bool has_form = form && stbtt_FindGlyphIndex(&font_info, (int)form) != 0;
        bool sideways = (form && !has_form) ||
            (cp >= 'A' && cp <= 'Z') || (cp >= 'a' && cp <= 'z');
        bool corner = cp == 0x3001 || cp == 0x3002 || cp == 0xff0c;
        const glyph_entry_t *g = get_glyph(has_form ? form : cp, size);
        if (g && g->bitmap) {
            int spread = bold ? styled_extra(size, 1) : 0;
            int glyph_width = g->width + spread;
            int w = sideways ? g->height : glyph_width;
            int h = sideways ? glyph_width : g->height;
            int x = corner ? center_x + px / 2 - w - px / 10 : center_x - w / 2;
            int y = corner ? top + px / 10 : top + (advance - h) / 2;
            for (int gy = 0; gy < g->height; ++gy) {
                const uint8_t *row = g->bitmap + gy * g->width;
                for (int gx = 0; gx < glyph_width; ++gx) {
                    int dx = x + (sideways ? g->height - 1 - gy : gx);
                    int dy = y + (sideways ? gx : gy);
                    uint8_t alpha = spread ? bold_coverage(row, gx, g->width, spread) : row[gx];
                    if (alpha && dy >= top && dy < top + advance)
                        epd_draw_pixel(dx, dy, mix_ink(alpha, 0, 15) << 4, fb);
                }
            }
        }
        top += advance + tracking;
    }
}
void ttf_draw_vertical_px(uint8_t *fb, int center_x, int top, int height, int px,
                          const char *text, int tracking) {
    draw_vertical_text(fb, center_x, top, height, px, text, tracking, false);
}
void ttf_draw_vertical_bold_px(uint8_t *fb, int center_x, int top, int height, int px,
                               const char *text) {
    draw_vertical_text(fb, center_x, top, height, px, text, 0, true);
}
