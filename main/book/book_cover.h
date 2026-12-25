#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define BOOK_COVER_W 176
#define BOOK_COVER_H 240
#define BOOK_COVER_SMALL_W 200
#define BOOK_COVER_SMALL_H 216
#define BOOK_COVER_LARGE_W 284
#define BOOK_COVER_LARGE_H 300
#define BOOK_COVER_INTRO_W 420
#define BOOK_COVER_INTRO_H 490

typedef enum { BOOK_COVER_SMALL, BOOK_COVER_LARGE, BOOK_COVER_INTRO, BOOK_COVER_SIZE_COUNT } book_cover_size_t;
// 大面积中灰更容易显出前一帧轮廓；仅少量采样，避免拖慢封面绘制。
// Broad midtones expose old outlines. Sample sparsely to keep cover painting cheap.
static inline bool book_cover_has_flat_midtones(const uint8_t *gray, unsigned width, unsigned height) {
    if (!gray || !width || !height) return false;
    unsigned midtones = 0;
    for (unsigned y = 0; y < 12; ++y) {
        const size_t row = (size_t)((2 * y + 1) * height / 24) * width;
        for (unsigned x = 0; x < 12; ++x) {
            const uint8_t tone = gray[row + (2 * x + 1) * width / 24];
            if (tone >= 111 && tone <= 144) ++midtones;
        }
    }
    return midtones >= 96;
}
static inline void book_cover_bounds(book_cover_size_t size, unsigned *width, unsigned *height) {
    switch (size) {
    case BOOK_COVER_INTRO: *width = BOOK_COVER_INTRO_W; *height = BOOK_COVER_INTRO_H; break;
    case BOOK_COVER_LARGE: *width = BOOK_COVER_LARGE_W; *height = BOOK_COVER_LARGE_H; break;
    default: *width = BOOK_COVER_SMALL_W; *height = BOOK_COVER_SMALL_H; break;
    }
}
static inline size_t book_cover_capacity(book_cover_size_t size) {
    unsigned width, height;
    book_cover_bounds(size, &width, &height);
    return (size_t)width * height;
}
// Decode an image to a chosen grayscale size; output is one byte per pixel.
bool book_image_grayscale(const uint8_t *data, size_t size, bool png,
                          unsigned out_width, unsigned out_height, uint8_t *out);
/// 封面按已算好的等比尺寸取样，保留整张图。/ Sample the entire cover at its fitted target size.
bool book_cover_image_grayscale(const uint8_t *data, size_t size, bool png,
                                unsigned width, unsigned height, uint8_t *out);
bool book_image_dimensions(const uint8_t *data, size_t size, bool png,
                           unsigned *width, unsigned *height);
/// Each cropped row contains premultiplied gray and alpha byte pairs.
typedef void (*book_png_alpha_row_fn)(void *context, unsigned y, const uint8_t *gray_alpha);
bool book_png_alpha_rows(const uint8_t *data, size_t size, unsigned width, unsigned height,
                         book_png_alpha_row_fn draw, void *context);

/// 源图取样窗口，按「填满目标再居中裁剪」计算。
/// 长宽比不同时按长边铺满、裁掉多余的一边，绝不拉伸。
/// Source sampling window computed as cover-then-centre-crop: the longer side fills the target
/// and the excess on the other axis is cropped, so a mismatched aspect ratio is never stretched.
typedef struct {
    unsigned x, y, width, height;
} book_crop_t;

book_crop_t book_cover_crop(unsigned src_width, unsigned src_height,
                            unsigned dst_width, unsigned dst_height);

/// 优先读取书内封面，缺少或无法解码时按书籍标识生成并缓存灰阶封面。
/// Prefer a valid embedded cover; otherwise generate and cache a deterministic grayscale cover.
/// Cache-only probes never extract EPUB resources. On a new media session, deferred loads
/// validate current cover bytes before reusing persistent artwork; size/mtime alone are insufficient.
/// Generated covers that depend on external glyphs remain session-local. Missing/bad derived
/// caches fall back to the existing decoder/template; source books and progress are never edited.
/// 仅缓存探测不提取EPUB；新介质会话延后核对实际封面内容后复用。外部字形模板仍按会话缓存。
/// 容量由尺寸档位确定，返回紧密排列的实际宽高。/ Capacity follows the size tier; return tightly packed pixels and their actual dimensions.
/// 只检查持久缩略图是否存在，读取时仍须完整校验。/ Probe for a fitted file. The loader still verifies it.
bool book_cover_fitted_file_exists(const char *path, book_cover_size_t size);
/// 读取已检查尺寸和文件属性的首帧缩略图，调用方仍须安排原图核验。/ Read a stamped first-frame thumbnail and still schedule source verification.
bool book_cover_load_startup_thumbnail(const char *path, const char *title, const char *author,
                                      book_cover_size_t size, uint8_t *out, unsigned *width, unsigned *height);
bool book_cover_load_fitted_gray(const char *path, const char *title, const char *author,
                                book_cover_size_t size, uint8_t *out, bool allow_decode, bool *pending,
                                unsigned *width, unsigned *height);

/// 首页和书架空闲时补齐其它尺寸，每轮最多一张。/ Prepare other cover sizes on idle Home and shelf ticks, at most one image per tick.
void book_cover_warm_tick(int64_t now_ms, bool idle);

/// 完整封面等比缩入边界，不裁切；输出至少1像素。/ Contain the entire source within bounds without cropping, at least one pixel.
static inline void book_cover_fit_size(unsigned source_w,unsigned source_h,unsigned max_w,unsigned max_h,unsigned *width,unsigned *height){
    if(!source_w||!source_h||!max_w||!max_h){*width=*height=0;return;}
    if((uint64_t)source_w*max_h>(uint64_t)source_h*max_w){*width=max_w;*height=(unsigned)((uint64_t)max_w*source_h/source_w);}
    else{*height=max_h;*width=(unsigned)((uint64_t)max_h*source_w/source_h);}
    if(!*width)*width=1;
    if(!*height)*height=1;
}
// 封面按最终显示尺寸裁角，首页与书架共用。/ Clip covers at their final display size on both Home and the shelf.
#define BOOK_COVER_RADIUS 7
