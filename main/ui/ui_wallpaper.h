/* SPDX-License-Identifier: Apache-2.0 */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "epd_highlevel.h"
#include "ui_wallpaper_rotation.h"

/// 只读试解码图片；screen_ratio要求壁纸比例，否则接受横图，不生成缩略图缓存。
/// Read-only image probe, optionally requiring the screen aspect; never writes a thumbnail cache.
bool ui_wallpaper_probe_image(const char *path,bool screen_ratio);

/// 按原比例居中裁切并铺满区域；预览与锁屏共用。
/// Center-crop an SD image at its original aspect ratio to cover preview and lock screen.
bool ui_wallpaper_draw(uint8_t *framebuffer, const char *path, EpdRect area);
/// 从源图按横幅比例居中取样。/ Sample a centered crop at the banner aspect ratio.
bool ui_wallpaper_draw_banner(uint8_t *framebuffer, const char *path, EpdRect area);
/// Composite a transparent PNG over an existing frame. Repaint the area if decoding fails.
bool ui_reading_cover_draw(uint8_t *framebuffer, const char *path, EpdRect area);
bool ui_reading_cover_draw_lock(uint8_t *framebuffer);
wallpaper_rotation_status_t ui_reading_cover_check_subtree(const char *directory);

/// 居中填满圆角区域并裁切四角，用于设置页头像。
/// Center-crop into a rounded area for the settings avatar.
bool ui_wallpaper_draw_rounded(uint8_t *framebuffer, const char *path, EpdRect area, int radius);

/// 每次真实休眠仅调用一次，成功绘制后记住轮播选择。/ Call once per actual sleep and remember rotation only after a successful draw.
bool ui_wallpaper_draw_lock(uint8_t *framebuffer);
/// 不依赖 TF、字体或动态分配的白底文字兜底。/ White text fallback with no SD, runtime font, or allocation.
void ui_wallpaper_draw_lock_fallback(uint8_t *framebuffer);
/// 验证目录至少有一张可解码图片；不会保存或推进轮播。/ Validate at least one decodable image without persisting or advancing rotation.
bool ui_wallpaper_check_directory(uint8_t *framebuffer, const char *directory);

/// 验证 JPG/PNG 解码与壁纸宽高比，不修改画面。/ Validate JPG/PNG decoding and wallpaper aspect without painting.
bool ui_wallpaper_eligible(const char *path);
wallpaper_rotation_status_t ui_wallpaper_check_subtree(const char *directory);
