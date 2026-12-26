/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 *
 * 中文：壁纸预览与锁屏共用的 TF 图片缩放和灰阶绘制。
 * English: Shared SD image scaling and grayscale rendering for wallpaper preview and lock.
 */

#include "ui_wallpaper.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#ifdef ESP_PLATFORM
#define lstat stat
#endif

#include "book_cover.h"
#include "bundled_assets.h"
#include "content_library.h"
#include "../assets/lock_fallback_text.h"
#include "esp_heap_caps.h"
#include "ui_image_dither.h"
#include "ui_kit.h"
#include "ui_wallpaper_crop.h"
#include "ui_wallpaper_rotation.h"
#include "settings.h"
#include "esp_random.h"
#include "wallpaper_preferences.h"

static bool inside_rounded(EpdRect area, int radius, int x, int y) {
    if (radius <= 0) return true;
    int local_x = x - area.x, local_y = y - area.y;
    int center_x = local_x < radius ? radius - 1 :
                   local_x >= area.width - radius ? area.width - radius : local_x;
    int center_y = local_y < radius ? radius - 1 :
                   local_y >= area.height - radius ? area.height - radius : local_y;
    int dx = local_x - center_x, dy = local_y - center_y;
    return dx * dx + dy * dy <= radius * radius;
}

// 仅头像自动裁掉明显的白色留边，并保持主体周围少量呼吸空间。
// Trim obvious white avatar margins while keeping a small amount of space around the subject.
static bool avatar_content_crop(const uint8_t *gray, unsigned width, unsigned height,
                                EpdRect area, int *crop_x, int *crop_y, int *crop_w, int *crop_h) {
    if (width < 24 || height < 24) return false;
    unsigned min_x = width, min_y = height, max_x = 0, max_y = 0, ink = 0;
    for (unsigned y = 0; y < height; ++y) {
        for (unsigned x = 0; x < width; ++x) {
            if (gray[(size_t)y * width + x] >= 245) continue;
            if (x < min_x) min_x = x;
            if (x > max_x) max_x = x;
            if (y < min_y) min_y = y;
            if (y > max_y) max_y = y;
            ++ink;
        }
    }
    if (ink < (uint64_t)width * height / 50) return false;
    int pad = (int)(width < height ? width : height) / 32;
    if (pad < 2) pad = 2;
    int box_w = (int)(max_x - min_x + 1) + pad * 2;
    int box_h = (int)(max_y - min_y + 1) + pad * 2;
    int w = box_w, h = box_h;
    if ((int64_t)w * area.height < (int64_t)h * area.width)
        w = (int)(((int64_t)h * area.width + area.height - 1) / area.height);
    else
        h = (int)(((int64_t)w * area.height + area.width - 1) / area.width);
    if (w > (int)width || h > (int)height ||
        ((int64_t)w * 10 > (int64_t)width * 9 &&
         (int64_t)h * 10 > (int64_t)height * 9)) return false;
    int x = ((int)min_x + (int)max_x + 1 - w) / 2;
    int y = ((int)min_y + (int)max_y + 1 - h) / 2;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (x + w > (int)width) x = (int)width - w;
    if (y + h > (int)height) y = (int)height - h;
    *crop_x = x; *crop_y = y; *crop_w = w; *crop_h = h;
    return true;
}

static bool draw_image(uint8_t *fb, const char *path, EpdRect area, int radius, bool crop_at_decode) {
    if (!fb || !path || strncmp(path, "/sdcard/", 8) ||
        area.width <= 0 || area.height <= 0 ||
        area.x < 0 || area.y < 0 ||
        area.x + area.width > UI_LOCK_WIDTH || area.y + area.height > UI_LOCK_HEIGHT)
        return false;
    const char *ext = strrchr(path, '.');
    bool png = ext && !strcasecmp(ext, ".png");
    if (!ext || (!png && strcasecmp(ext, ".jpg") && strcasecmp(ext, ".jpeg"))) return false;
    struct stat st;
    size_t bytes=0;
    uint8_t *encoded=NULL;
    bool ok=false;
    if (!stat(path,&st)&&st.st_size>0&&st.st_size<=2*1024*1024) {
        FILE *file=fopen(path,"rb");
        if(file){
            bytes=(size_t)st.st_size;
            encoded=heap_caps_malloc(bytes,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
            ok=encoded&&fread(encoded,1,bytes,file)==bytes;
            fclose(file);
        }
    }
    if (!ok&&!strcmp(path,CONTENT_BANNER_DEFAULT_IMAGE)) {
        free(encoded);
        encoded=bundled_banner_png(&bytes);
        ok=encoded!=NULL;
    }
    unsigned source_w = 0, source_h = 0;
    if (ok) ok = book_image_dimensions(encoded, bytes, png, &source_w, &source_h);
    unsigned width = (unsigned)area.width, height = (unsigned)area.height;
    bool source_wider = ok && (uint64_t)source_w * height > (uint64_t)source_h * width;
    if (!crop_at_decode && ok) {
        if (source_wider) width = (unsigned)(((uint64_t)height * source_w + source_h - 1) / source_h);
        else height = (unsigned)(((uint64_t)width * source_h + source_w - 1) / source_w);
    }
    if (!width) width = 1;
    if (!height) height = 1;
    // 保持原始宽高比，并受解码器边长限制；宽图只缩一次，避免过度降采样。
    // Preserve source aspect ratio within decoder limits; avoid repeatedly downsampling wide photos.
    if (width > 1216u) {
        width = 1216u;
        height = (unsigned)(((uint64_t)width * source_h + source_w / 2u) / source_w);
    } else if (height > 1216u) {
        height = 1216u;
        width = (unsigned)(((uint64_t)height * source_w + source_h / 2u) / source_h);
    }
    if (!width) width = 1;
    if (!height) height = 1;
    // 缓冲区最多一屏像素；最终从原比例灰阶图居中裁切到目标区域。
    // Cap the buffer to one screen and center-crop the aspect-preserved gray image to the target.
    while (ok && (width > 1216u || height > 1216u ||
                  (uint64_t)width * height > 684u * 1216u)) {
        width = (width * 3u + 3u) / 4u;
        height = (height * 3u + 3u) / 4u;
    }
    uint8_t *gray = ok ? heap_caps_malloc((size_t)width * height, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) : NULL;
    if (!gray) ok = false;
    if (ok) ok = book_image_grayscale(encoded, bytes, png, width, height, gray);
    free(encoded);
    if (!ok) { free(gray); return false; }
    ui_wallpaper_crop_t center = ui_wallpaper_center_crop(width, height,
                                                           (unsigned)area.width, (unsigned)area.height);
    int crop_x = (int)center.x, crop_y = (int)center.y;
    int crop_w = (int)center.width, crop_h = (int)center.height;
    if (radius > 0) avatar_content_crop(gray, width, height, area,
                                        &crop_x, &crop_y, &crop_w, &crop_h);
    for (int y = area.y; y < area.y + area.height; ++y)
        for (int x = area.x; x < area.x + area.width; ++x) {
            if (!inside_rounded(area, radius, x, y)) continue;
            int source_x = crop_x + (int)((int64_t)(x - area.x) * crop_w / area.width);
            int source_y = crop_y + (int)((int64_t)(y - area.y) * crop_h / area.height);
            epd_draw_pixel(x, y,
                ui_image_dither_gray(gray[(size_t)source_y * width + source_x],
                                     x, y), fb);
        }
    free(gray);
    return true;
}

bool ui_wallpaper_draw(uint8_t *fb, const char *path, EpdRect area) {
    return draw_image(fb, path, area, 0, false);
}

bool ui_wallpaper_draw_banner(uint8_t *fb, const char *path, EpdRect area) {
    return draw_image(fb, path, area, 0, true);
}

typedef struct { uint8_t *fb; EpdRect area; } reading_cover_draw_t;

static void reading_cover_row(void *context, unsigned row, const uint8_t *pixels) {
    reading_cover_draw_t *draw = context;
    int y = draw->area.y + (int)row;
    for (int x = draw->area.x; x < draw->area.x + draw->area.width; ++x, pixels += 2) {
        unsigned alpha = pixels[1];
        if (!alpha) continue;
        unsigned gray = pixels[0];
        if (alpha < 255) {
            unsigned background = ui_read_pixel(draw->fb, x, y) * 17u;
            gray += (background * (255u - alpha) + 127u) / 255u;
        }
        epd_draw_pixel(x, y, ui_image_dither_gray((uint8_t)gray, x, y), draw->fb);
    }
}

static bool reading_cover_decode(const char *path, unsigned width, unsigned height,
                                 book_png_alpha_row_fn draw, void *context) {
    if (!reading_cover_card_path_valid(path)) return false;
    struct stat st;
    if (lstat(path, &st) || !S_ISREG(st.st_mode) || st.st_size <= 0 || st.st_size > 2 * 1024 * 1024)
        return false;
    FILE *file = fopen(path, "rb");
    if (!file) return false;
    uint8_t *encoded = heap_caps_malloc((size_t)st.st_size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    bool read = encoded && fread(encoded, 1, (size_t)st.st_size, file) == (size_t)st.st_size;
    fclose(file);
    bool ok = read && book_png_alpha_rows(encoded, (size_t)st.st_size, width, height, draw, context);
    free(encoded);
    return ok;
}

bool ui_reading_cover_draw(uint8_t *fb, const char *path, EpdRect area) {
    if (!fb || area.width <= 0 || area.height <= 0 || area.x < 0 || area.y < 0 ||
        area.x + area.width > UI_LOCK_WIDTH || area.y + area.height > UI_LOCK_HEIGHT) return false;
    reading_cover_draw_t draw = {fb, area};
    return reading_cover_decode(path, area.width, area.height, reading_cover_row, &draw);
}

static void discard_cover_row(void *context, unsigned row, const uint8_t *pixels) {
    (void)context;
    (void)row;
    (void)pixels;
}

static bool check_reading_cover(const char *path, void *context) {
    (void)context;
    return reading_cover_decode(path, UI_LOCK_WIDTH, UI_LOCK_HEIGHT, discard_cover_row, NULL);
}

wallpaper_rotation_status_t ui_reading_cover_check_subtree(const char *directory) {
    if (!reading_cover_directory_valid(directory)) return WALLPAPER_ROTATION_INVALID;
    char selected[WALLPAPER_PREF_PATH_BYTES];
    wallpaper_rotation_status_t status;
    wallpaper_rotation_pick_checked(directory, NULL, 0, check_reading_cover, NULL,
                                    selected, sizeof(selected), &status);
    return status;
}

enum { READING_LOCK_FRAME_BYTES = UI_LOCK_WIDTH * UI_LOCK_HEIGHT / 2 };
typedef struct { uint8_t *fb; uint8_t *base; } cover_rotation_draw_t;

static bool draw_rotating_cover(const char *path, void *context) {
    cover_rotation_draw_t *draw = context;
    // 候选解码失败可能留下半张书封，下一张从原始正文重新合成。
    // A failed decode may leave partial pixels. Composite each candidate over the original page.
    memcpy(draw->fb, draw->base, READING_LOCK_FRAME_BYTES);
    return ui_reading_cover_draw(draw->fb, path, (EpdRect){0, 0, UI_LOCK_WIDTH, UI_LOCK_HEIGHT});
}

bool ui_reading_cover_draw_lock(uint8_t *fb) {
    const char *path = app_settings_reading_cover_path();
    if (!fb || !path[0]) return false;
    if (!app_settings_reading_cover_rotating())
        return ui_reading_cover_draw(fb, path, (EpdRect){0, 0, UI_LOCK_WIDTH, UI_LOCK_HEIGHT});

    uint8_t *base = heap_caps_malloc(READING_LOCK_FRAME_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!base) return false;
    memcpy(base, fb, READING_LOCK_FRAME_BYTES);
    wallpaper_preferences_t prefs = {0};
    if (reading_cover_preferences_load(&prefs) != ESP_OK || strcmp(path, prefs.path)) prefs.last[0] = '\0';
    cover_rotation_draw_t draw = {fb, base};
    char selected[WALLPAPER_PREF_PATH_BYTES];
    bool ok = wallpaper_rotation_pick(path, prefs.last, esp_random(), draw_rotating_cover,
                                      &draw, selected, sizeof(selected));
    if (!ok) memcpy(fb, base, READING_LOCK_FRAME_BYTES);
    free(base);
    if (ok && strcmp(selected, prefs.last)) {
        strlcpy(prefs.path, path, sizeof(prefs.path));
        strlcpy(prefs.last, selected, sizeof(prefs.last));
        (void)reading_cover_preferences_save(&prefs);
    }
    return ok;
}

bool ui_wallpaper_draw_rounded(uint8_t *fb, const char *path, EpdRect area, int radius) {
    if (radius < 0 || radius > area.width / 2 || radius > area.height / 2) return false;
    return draw_image(fb, path, area, radius, false);
}

bool ui_wallpaper_probe_image(const char *path,bool screen_ratio){
    if(!wallpaper_card_path_valid(path))return false;
    const char *ext=strrchr(path,'.');bool png=ext&&!strcasecmp(ext,".png");
    if(!ext||(!png&&strcasecmp(ext,".jpg")&&strcasecmp(ext,".jpeg")))return false;
    struct stat st;if(stat(path,&st)||!S_ISREG(st.st_mode)||st.st_size<=0||st.st_size>2*1024*1024)return false;
    uint8_t *data=heap_caps_malloc((size_t)st.st_size,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);if(!data)return false;
    FILE *f=fopen(path,"rb");if(!f){free(data);return false;}
    bool ok=fread(data,1,(size_t)st.st_size,f)==(size_t)st.st_size&&!ferror(f);if(fclose(f))ok=false;
    unsigned w=0,h=0;ok=ok&&book_image_dimensions(data,(size_t)st.st_size,png,&w,&h)&&w&&h&&(uint64_t)w*h<=8u*1024u*1024u;
    if (ok && screen_ratio) ok = w * 2u >= h && w * 4u <= h * 3u;
    uint8_t test[64];if(ok)ok=book_image_grayscale(data,(size_t)st.st_size,png,8,8,test);
    free(data);return ok;
}
bool ui_wallpaper_eligible(const char *path){return ui_wallpaper_probe_image(path,true);}
typedef struct {uint8_t *fb;EpdRect area;} wallpaper_draw_context_t;
static bool rotation_draw(const char *path,void *context){wallpaper_draw_context_t *draw=context;return ui_wallpaper_eligible(path)&&ui_wallpaper_draw(draw->fb,path,draw->area);}
static bool rotation_check(const char *path,void *context){(void)context;return ui_wallpaper_eligible(path);}
wallpaper_rotation_status_t ui_wallpaper_check_subtree(const char *directory){
    char selected[288];wallpaper_rotation_status_t status;
    wallpaper_rotation_pick_checked(directory,NULL,0,rotation_check,NULL,selected,sizeof(selected),&status);return status;
}
bool ui_wallpaper_check_directory(uint8_t *fb,const char *directory){(void)fb;return ui_wallpaper_check_subtree(directory)==WALLPAPER_ROTATION_OK;}
static bool draw_default_wallpaper(uint8_t *fb,EpdRect area,bool remember){
    const char *const paths[]={PICO_WALLPAPER_LEGACY_DEFAULT,PICO_WALLPAPER_DEFAULT};
    for(size_t i=0;i<sizeof(paths)/sizeof(paths[0]);++i)if(ui_wallpaper_draw(fb,paths[i],area)){
        if(remember)app_settings_note_wallpaper(paths[i]);
        return true;
    }
    return false;
}
bool ui_wallpaper_draw_lock(uint8_t *fb){
    EpdRect area={0,0,UI_LOCK_WIDTH,UI_LOCK_HEIGHT};
    if(!app_settings_wallpaper_rotating()){
        const char *path=app_settings_wallpaper_path();
        if(!path[0])return draw_default_wallpaper(fb,area,true);
        bool ok=ui_wallpaper_draw(fb,path,area);if(ok)app_settings_note_wallpaper(path);return ok;
    }
    wallpaper_draw_context_t draw={fb,area};char selected[288];
    bool ok=wallpaper_rotation_pick(app_settings_wallpaper_path(),app_settings_wallpaper_last(),esp_random(),rotation_draw,&draw,selected,sizeof(selected));
    if(ok)app_settings_note_wallpaper(selected);
    else ok=draw_default_wallpaper(fb,area,false);
    return ok;
}

static void draw_lock_text_line(uint8_t *fb, const uint8_t *bits,
                                int width, int height, int screen_width, int top) {
    const int left = (screen_width - width) / 2;
    const int stride = (width + 7) / 8;
    for (int y = 0; y < height; ++y) {
        const uint8_t *row = bits + y * stride;
        for (int x = 0; x < width; ++x)
            if (row[x / 8] & (0x80u >> (x % 8)))
                epd_draw_pixel(left + x, top + y, UI_GRAY_BLACK, fb);
    }
}

void ui_wallpaper_draw_lock_fallback(uint8_t *fb) {
    const int width = epd_rotated_display_width();
    const int height = epd_rotated_display_height();
    const int text_height = LOCK_FALLBACK_TITLE_HEIGHT + LOCK_FALLBACK_LINE_GAP + LOCK_FALLBACK_CREDIT_HEIGHT;
    const int top = (height - text_height) / 2;
    // 直接写当前帧缓冲，缺卡或内存紧张时也能替换失败绘制留下的像素。
    // Replace any partial wallpaper directly in the existing frame, even without SD or free heap.
    memset(fb, 0xff, (size_t)width * height / 2);
    draw_lock_text_line(fb, lock_fallback_title_bits, LOCK_FALLBACK_TITLE_WIDTH,
                        LOCK_FALLBACK_TITLE_HEIGHT, width, top);
    draw_lock_text_line(fb, lock_fallback_credit_bits, LOCK_FALLBACK_CREDIT_WIDTH,
                        LOCK_FALLBACK_CREDIT_HEIGHT, width,
                        top + LOCK_FALLBACK_TITLE_HEIGHT + LOCK_FALLBACK_LINE_GAP);
}
