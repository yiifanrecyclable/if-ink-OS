/* SPDX-License-Identifier: Apache-2.0
 * 中文：挂载、文件管理与传输共享 TF 图片目录。/ Shared TF image locations for mounting, browsing, and transfer.
 */
#pragma once

#define PICO_PICTURES_REL "pictures"
#define PICO_BANNER_REL PICO_PICTURES_REL "/banner pic"
#define PICO_WALLPAPER_REL PICO_PICTURES_REL "/wallpaper"
#define PICO_READING_COVERS_REL PICO_PICTURES_REL "/reading covers"
#define PICO_BANNER_LEGACY_REL "banner pic"

#define PICO_PICTURES_PATH "/sdcard/" PICO_PICTURES_REL
#define PICO_BANNER_PATH "/sdcard/" PICO_BANNER_REL
#define PICO_WALLPAPER_PATH "/sdcard/" PICO_WALLPAPER_REL
#define PICO_READING_COVERS_PATH "/sdcard/" PICO_READING_COVERS_REL
#define PICO_READING_COVER_BUNDLED_NAME "动物书封.png"
#define PICO_BANNER_LEGACY_PATH "/sdcard/" PICO_BANNER_LEGACY_REL
#define PICO_BANNER_BUNDLED_NAME "思考大猩猩.png"
#define PICO_WALLPAPER_DEFAULT PICO_WALLPAPER_PATH "/默认壁纸.png"
#define PICO_WALLPAPER_LEGACY_DEFAULT PICO_PICTURES_PATH "/默认壁纸.png"
