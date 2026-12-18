/* SPDX-License-Identifier: Apache-2.0 */
#include "book_cover.h"
#include "book_cover_auto.h"
#include "book_epub.h"
#include "book_gif.h"
#include "book_image_header.h"
#include "book_title.h"
#include <errno.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include "esp_heap_caps.h"
#include "jpeg_decoder.h"
#include "JPEGDEC.h"
#include "png.h"

static void *cover_alloc(size_t n) {
    return heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
}
static uint8_t luminance(uint8_t r, uint8_t g, uint8_t b) {
    return (uint8_t)(((unsigned)r * 77 + (unsigned)g * 150 + (unsigned)b * 29) >> 8);
}

// 封面在像素覆盖范围的 1/4 和 3/4 处各采样一次，减少缩小时细线漏采和锯齿。
// Sample at a quarter and three quarters of the output footprint to preserve fine lines when reducing covers.
static unsigned cover_sample(unsigned at, unsigned source, unsigned target, unsigned quarter) {
    return ((4u * at + quarter) * source) / (4u * target);
}

book_crop_t book_cover_crop(unsigned src_width, unsigned src_height,
                            unsigned dst_width, unsigned dst_height) {
    book_crop_t crop = {0, 0, src_width, src_height};
    if (!src_width || !src_height || !dst_width || !dst_height) return crop;
    // 比较 dst_w/src_w 与 dst_h/src_h，用交叉相乘避免浮点。
    // Compare dst_w/src_w against dst_h/src_h by cross-multiplying, avoiding floating point.
    if ((uint64_t)dst_width * src_height >= (uint64_t)dst_height * src_width) {
        // 宽边受限：占满整宽，上下居中裁。/ Width-bound: keep the full width, crop top and bottom.
        unsigned height = (unsigned)((uint64_t)dst_height * src_width / dst_width);
        if (height < 1) height = 1;
        if (height > src_height) height = src_height;
        crop.height = height;
        crop.y = (src_height - height) / 2;
    } else {
        // 高边受限：占满整高，左右居中裁。/ Height-bound: keep the full height, crop left and right.
        unsigned width = (unsigned)((uint64_t)dst_width * src_height / dst_height);
        if (width < 1) width = 1;
        if (width > src_width) width = src_width;
        crop.width = width;
        crop.x = (src_width - width) / 2;
    }
    return crop;
}

/* ---- 渐进式 JPEG / Progressive JPEG ---- */

// EIGHT_BIT_GRAYSCALE 下 pPixels 每像素一个字节。JPEGDEC 按 MCU 块回调：块内 stride 是
// iWidth，只有 iWidthUsed 列有效，坐标落在 JPEGDEC 缩放后的空间里。
// Under EIGHT_BIT_GRAYSCALE pPixels holds one byte per pixel. JPEGDEC calls back per MCU
// block: the stride inside a block is iWidth, only iWidthUsed columns are valid, and the
// coordinates live in JPEGDEC's reduced space.
typedef struct {
    uint8_t *plane;
    unsigned stride, height;
} jpegdec_plane_t;

static int jpegdec_collect(JPEGDRAW *draw) {
    jpegdec_plane_t *plane = draw->pUser;
    if (!plane || !plane->plane || draw->iBpp != 8 || !draw->pPixels || draw->iWidth < 1) return 0;
    const uint8_t *src = (const uint8_t *)draw->pPixels;
    const int columns = draw->iWidthUsed < draw->iWidth ? draw->iWidthUsed : draw->iWidth;
    for (int row = 0; row < draw->iHeight; ++row) {
        size_t y = (size_t)draw->y + row;
        if (draw->y + row < 0 || y >= plane->height) break;
        for (int column = 0; column < columns; ++column) {
            if (draw->x + column < 0) continue;
            size_t x = (size_t)draw->x + column;
            if (x >= plane->stride) continue;
            plane->plane[y * plane->stride + x] = src[(size_t)row * draw->iWidth + column];
        }
    }
    return 1;
}

// ESP-IDF 下 JPEGDEC 只提供 C++ 类，组件里有一层 extern "C" 包装。
// Under ESP-IDF JPEGDEC only offers the C++ class; the component wraps it with C linkage.
extern int jpegdec_gray_decode(const uint8_t *data, int size, JPEG_DRAW_CALLBACK *draw,
                               void *user, bool reduced);

// 渐进式只取 1/8；非渐进灰度图优先保留原始细节。/ Progressive uses 1/8; baseline grayscale keeps full detail when possible.
static bool jpegdec_gray(const uint8_t *data, size_t size, unsigned frame_width,
                         unsigned frame_height, unsigned out_width, unsigned out_height,
                         uint8_t *out, bool reduced, bool fitted) {
    if (!data || size < 4 || size > INT32_MAX || !frame_width || !frame_height) return false;
    jpegdec_plane_t plane = {
        .stride = reduced ? (frame_width + 7) / 8 : frame_width,
        .height = reduced ? (frame_height + 7) / 8 : frame_height,
    };
    if (plane.stride > 4096 || plane.height > 4096 ||
        (size_t)plane.stride * plane.height > 3u * 1024u * 1024u) return false;
    plane.plane = cover_alloc((size_t)plane.stride * plane.height);
    if (!plane.plane) return false;
    memset(plane.plane, 0xFF, (size_t)plane.stride * plane.height);
    const bool decoded = jpegdec_gray_decode(data, (int)size, jpegdec_collect, &plane, reduced) != 0;
    bool ok = false;
    if (decoded) {
        // 灰度平面按长边铺满并居中裁剪。/ Fill the longer side and centre-crop the luma plane.
        const book_crop_t crop = fitted ? (book_crop_t){0,0,plane.stride,plane.height} :
            book_cover_crop(plane.stride, plane.height, out_width, out_height);
        for (unsigned y = 0; y < out_height; ++y) {
            unsigned sy = crop.y + cover_sample(y, crop.height, out_height, fitted ? 1 : 0);
            unsigned sy2 = fitted ? cover_sample(y, crop.height, out_height, 3) : sy;
            const uint8_t *row = plane.plane + (size_t)sy * plane.stride;
            const uint8_t *row2 = plane.plane + (size_t)sy2 * plane.stride;
            for (unsigned x = 0; x < out_width; ++x) {
                unsigned sx = crop.x + cover_sample(x, crop.width, out_width, fitted ? 1 : 0);
                unsigned gray = row[sx];
                if (fitted) {
                    unsigned sx2 = cover_sample(x, crop.width, out_width, 3);
                    gray = (gray + row[sx2] + row2[sx] + row2[sx2] + 2) / 4;
                }
                out[y * out_width + x] = (uint8_t)gray;
            }
        }
        ok = true;
    }
    free(plane.plane);
    return ok;
}

static uint8_t rgb565_gray(const uint8_t *p) {
    uint16_t color = (uint16_t)p[0] | (uint16_t)p[1] << 8;
    uint8_t r = (uint8_t)((color >> 11) & 31);
    uint8_t g = (uint8_t)((color >> 5) & 63);
    uint8_t b = (uint8_t)(color & 31);
    return luminance((uint8_t)((r << 3) | (r >> 2)), (uint8_t)((g << 2) | (g >> 4)),
                     (uint8_t)((b << 3) | (b >> 2)));
}

static bool jpeg_gray(const uint8_t *data, size_t size, unsigned out_width,
                      unsigned out_height, uint8_t *out, bool fitted) {
    if (size > UINT32_MAX) return false;
    uint8_t sof = 0, components = 0;
    unsigned frame_width = 0, frame_height = 0;
    if (book_jpeg_frame(data, size, &sof, &frame_width, &frame_height, &components)) {
        // ESP32-S3 ROM 解不出单分量灰度 JPEG；使用同一个软件灰度解码器。
        // Use the software luma decoder for single-component JPEGs the ESP32-S3 ROM cannot decode.
        if (sof == 0xC2)
            return jpegdec_gray(data, size, frame_width, frame_height, out_width, out_height, out, true, fitted);
        if (sof == 0xC0 && components == 1 &&
            (jpegdec_gray(data, size, frame_width, frame_height, out_width, out_height, out, false, fitted) ||
             jpegdec_gray(data, size, frame_width, frame_height, out_width, out_height, out, true, fitted))) return true;
    }
    esp_jpeg_image_cfg_t cfg = { .indata = (uint8_t *)data, .indata_size = (uint32_t)size,
                                 .out_format = JPEG_IMAGE_FORMAT_RGB565 };
    esp_jpeg_image_output_t info = {0};
    size_t limit = fitted || (out_width <= BOOK_COVER_W && out_height <= BOOK_COVER_H)
        ? 3u * 1024u * 1024u : 6u * 1024u * 1024u;
    bool decoded = false;
    for (int scale = JPEG_IMAGE_SCALE_0; scale <= JPEG_IMAGE_SCALE_1_8; ++scale) {
        cfg.out_scale = scale;
        if (esp_jpeg_get_image_info(&cfg, &info) != ESP_OK) return false;
        if (!info.width || !info.height || !info.output_len || info.output_len > limit) continue;
        uint8_t *pixels = cover_alloc(info.output_len);
        if (!pixels) continue;
        cfg.outbuf = pixels;
        cfg.outbuf_size = info.output_len;
        if (esp_jpeg_decode(&cfg, &info) == ESP_OK) {
            // 长边铺满再居中裁剪，长宽比不同也不拉伸。
            // Fill by the longer side and centre-crop, so a different aspect ratio is not stretched.
            const book_crop_t crop = fitted ? (book_crop_t){0,0,info.width,info.height} :
                book_cover_crop(info.width, info.height, out_width, out_height);
            for (unsigned y = 0; y < out_height; ++y) {
                unsigned sy = crop.y + cover_sample(y, crop.height, out_height, fitted ? 1 : 0);
                unsigned sy2 = fitted ? cover_sample(y, crop.height, out_height, 3) : sy;
                const uint8_t *row = pixels + (size_t)sy * info.width * 2;
                const uint8_t *row2 = pixels + (size_t)sy2 * info.width * 2;
                for (unsigned x = 0; x < out_width; ++x) {
                    unsigned sx = crop.x + cover_sample(x, crop.width, out_width, fitted ? 1 : 0);
                    unsigned gray = rgb565_gray(row + sx * 2);
                    if (fitted) {
                        unsigned sx2 = cover_sample(x, crop.width, out_width, 3);
                        gray = (gray + rgb565_gray(row + sx2 * 2) + rgb565_gray(row2 + sx * 2) +
                                rgb565_gray(row2 + sx2 * 2) + 2) / 4;
                    }
                    out[y * out_width + x] = (uint8_t)gray;
                }
            }
            decoded = true;
        }
        free(pixels);
        if (decoded) break;
    }
    return decoded;
}

typedef struct { const uint8_t *data; size_t size, pos; } png_input_t;
static void png_read_mem(png_structp png, png_bytep dst, png_size_t count) {
    png_input_t *input = png_get_io_ptr(png);
    if (count > input->size - input->pos) png_error(png, "truncated PNG");
    memcpy(dst, input->data + input->pos, count);
    input->pos += count;
}
static unsigned png_pixel_gray(const uint8_t *pixel) {
    unsigned gray = luminance(pixel[0], pixel[1], pixel[2]);
    return (gray * pixel[3] + 255u * (255u - pixel[3])) / 255u;
}
static void png_prepare_rgba(png_structp png, png_infop info) {
    int color = png_get_color_type(png, info), depth = png_get_bit_depth(png, info);
    bool transparency = png_get_valid(png, info, PNG_INFO_tRNS) != 0;
    if (depth == 16) png_set_strip_16(png);
    if (color == PNG_COLOR_TYPE_PALETTE) png_set_palette_to_rgb(png);
    if (color == PNG_COLOR_TYPE_GRAY && depth < 8) png_set_expand_gray_1_2_4_to_8(png);
    if (transparency) png_set_tRNS_to_alpha(png);
    if (color == PNG_COLOR_TYPE_GRAY || color == PNG_COLOR_TYPE_GRAY_ALPHA) png_set_gray_to_rgb(png);
    if (!(color & PNG_COLOR_MASK_ALPHA) && !transparency)
        png_set_filler(png, 0xff, PNG_FILLER_AFTER);
    png_read_update_info(png, info);
}
static bool png_gray(const uint8_t *data, size_t size, unsigned out_width,
                     unsigned out_height, uint8_t *out, bool fitted) {
    png_structp png = png_create_read_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    if (!png) return false;
    png_infop info = png_create_info_struct(png);
    if (!info) { png_destroy_read_struct(&png, NULL, NULL); return false; }
    uint8_t *volatile row = NULL;
    png_input_t input = {data, size, 0};
    bool ok = false;
    if (setjmp(png_jmpbuf(png))) goto done;
    png_set_read_fn(png, &input, png_read_mem);
    png_read_info(png, info);
    png_uint_32 width = png_get_image_width(png, info), height = png_get_image_height(png, info);
    if (!width || !height || width > 8192 || height > 8192) goto done;
    png_prepare_rgba(png, info);
    png_size_t stride = png_get_rowbytes(png, info);
    if (stride < width * 4 || stride > 65536) goto done;
    row = cover_alloc(stride);
    if (!row) goto done;
    unsigned next_y = 0;
    // 流式读取时裁剪窗口同时作用于行与列：窗口外的行直接丢弃，列按窗口取样。
    // The streaming reader applies the crop window to rows and columns alike: rows outside the
    // window are dropped and columns are sampled inside it.
    const book_crop_t crop = fitted ? (book_crop_t){0,0,width,height} :
        book_cover_crop(width, height, out_width, out_height);
    for (png_uint_32 y = 0; y < height; ++y) {
        png_read_row(png, row, NULL);
        while (next_y < out_height) {
            const unsigned first = crop.y + cover_sample(next_y, crop.height, out_height, fitted ? 1 : 0);
            const unsigned last = fitted ? cover_sample(next_y, crop.height, out_height, 3) : first;
            if (y != first && y != last) break;
            uint8_t *target = out + (size_t)next_y * out_width;
            for (unsigned x = 0; x < out_width; ++x) {
                unsigned sx = crop.x + cover_sample(x, crop.width, out_width, fitted ? 1 : 0);
                unsigned gray = png_pixel_gray(row + sx * 4);
                if (fitted) {
                    unsigned sx2 = cover_sample(x, crop.width, out_width, 3);
                    gray = (gray + png_pixel_gray(row + sx2 * 4) + 1) / 2;
                }
                target[x] = (uint8_t)(y == first ? gray : (target[x] + gray + 1) / 2);
            }
            if (y != last) break;
            ++next_y;
        }
    }
    ok = next_y == out_height;
done:
    free((void *)row);
    png_destroy_read_struct(&png, &info, NULL);
    return ok;
}

bool book_png_alpha_rows(const uint8_t *data, size_t size, unsigned width, unsigned height,
                         book_png_alpha_row_fn draw, void *context) {
    if (!data || !size || !width || !height || width > 1216 || height > 1216 || !draw) return false;
    png_structp png = png_create_read_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    if (!png) return false;
    png_infop info = png_create_info_struct(png);
    if (!info) { png_destroy_read_struct(&png, NULL, NULL); return false; }

    uint8_t *volatile rows = NULL;
    png_input_t input = {data, size, 0};
    bool ok = false;
    if (setjmp(png_jmpbuf(png))) goto done;
    png_set_read_fn(png, &input, png_read_mem);
    png_read_info(png, info);
    unsigned sw = png_get_image_width(png, info), sh = png_get_image_height(png, info);
    if (!sw || !sh || sw > 4096 || sh > 4096 || (uint64_t)sw * sh > 4u * 1024 * 1024 ||
        png_get_interlace_type(png, info) != PNG_INTERLACE_NONE ||
        (!(png_get_color_type(png, info) & PNG_COLOR_MASK_ALPHA) &&
         !png_get_valid(png, info, PNG_INFO_tRNS))) goto done;
    png_prepare_rgba(png, info);
    if (png_get_rowbytes(png, info) != sw * 4u) goto done;
    rows = cover_alloc(sw * 4u + width * 2u);
    if (!rows) goto done;
    uint8_t *scaled = rows + sw * 4u;
    book_crop_t crop = book_cover_crop(sw, sh, width, height);
    unsigned next_y = 0;
    bool transparent = false;
    for (unsigned y = 0; y < sh; ++y) {
        png_read_row(png, rows, NULL);
        if (next_y == height || y != crop.y + next_y * crop.height / height) continue;
        for (unsigned x = 0; x < width; ++x) {
            const uint8_t *rgba = rows + (crop.x + x * crop.width / width) * 4u;
            scaled[x * 2] = (uint8_t)((luminance(rgba[0], rgba[1], rgba[2]) * rgba[3] + 127u) / 255u);
            scaled[x * 2 + 1] = rgba[3];
            transparent |= rgba[3] < 255;
        }
        do {
            draw(context, next_y++, scaled);
        } while (next_y < height && y == crop.y + next_y * crop.height / height);
    }
    png_read_end(png, NULL);
    ok = next_y == height && transparent;
done:
    free((void *)rows);
    png_destroy_read_struct(&png, &info, NULL);
    return ok;
}

static bool image_grayscale(const uint8_t *data, size_t size, bool png,
                            unsigned out_width, unsigned out_height, uint8_t *out, bool fitted) {
    if (!data || !size || !out || !out_width || !out_height ||
        out_width > 1216 || out_height > 1216 || (size_t)out_width * out_height > 684u * 1216u)
        return false;
    if (!png && book_gif_signature(data, size)) return book_gif_gray(data, size, out_width, out_height, out);
    return png ? png_gray(data, size, out_width, out_height, out, fitted)
               : jpeg_gray(data, size, out_width, out_height, out, fitted);
}

bool book_image_grayscale(const uint8_t *data, size_t size, bool png,
                          unsigned out_width, unsigned out_height, uint8_t *out) {
    return image_grayscale(data, size, png, out_width, out_height, out, false);
}

bool book_cover_image_grayscale(const uint8_t *data, size_t size, bool png,
                                unsigned width, unsigned height, uint8_t *out) {
    return image_grayscale(data, size, png, width, height, out, true);
}

bool book_image_dimensions(const uint8_t *data, size_t size, bool png,
                           unsigned *width, unsigned *height) {
    if (!data || !width || !height) return false;
    *width = *height = 0;
    if (png) {
        if (!book_png_frame(data, size, width, height)) return false;
    } else if (book_gif_signature(data, size)) {
        return book_gif_frame(data, size, width, height);
    } else {
        unsigned frame_width = 0, frame_height = 0;
        // 帧头对基线、渐进式都能给出尺寸，而 esp_jpeg 只认基线。
        // The frame header yields the size for baseline and progressive alike, where esp_jpeg
        // only handles baseline.
        if (!book_jpeg_frame(data, size, NULL, &frame_width, &frame_height, NULL)) return false;
        *width = frame_width; *height = frame_height;
    }
    return *width > 0 && *height > 0 && *width <= 8192 && *height <= 8192;
}
