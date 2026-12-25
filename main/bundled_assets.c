/* SPDX-License-Identifier: Apache-2.0
 * 中文：内置背景、壁纸与透明书封流式解压到TF；保留已有同名文件，校验后原子安装。
 * English: Extract bundled banner, wallpaper and reading cover PNGs to TF, preserving existing files.
 */
#include "bundled_assets.h"
#include "../components/read_pico_media_paths.h"
#include "assets/bundled_banner.h"
#include "assets/bundled_reading_cover.h"
#include "assets/bundled_wallpaper.h"
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "zlib.h"
#ifndef PICO_HOST_SIMULATOR
#define lstat stat
#endif

static esp_err_t install_asset(const char *directory,const char *target,const char *part,const unsigned char *data,size_t length,size_t expected,uint32_t expected_crc) {
    struct stat st;
    if (!lstat(target, &st)) return S_ISREG(st.st_mode) ? ESP_OK : ESP_ERR_INVALID_STATE;
    if (errno != ENOENT) return ESP_FAIL;
    // 不创建挂载根目录；缺卡或拔卡后不能误写入其他文件系统。
    // Never create the mount root or spill files into another filesystem when media is absent.
    if (stat("/sdcard", &st) || !S_ISDIR(st.st_mode)) return ESP_ERR_NOT_FOUND;
    if (mkdir(directory, 0700) && errno != EEXIST) return ESP_FAIL;
    if (lstat(directory, &st) || !S_ISDIR(st.st_mode)) return ESP_ERR_INVALID_STATE;
    FILE *out = fopen(part, "wb");
    if (!out) return ESP_FAIL;
    z_stream stream = {0};
    stream.next_in = (Bytef *)data;
    stream.avail_in = length;
    int result = inflateInit(&stream);
    bool initialized = result == Z_OK, ok = initialized;
    uint8_t buffer[2048];
    uint32_t crc = crc32(0, Z_NULL, 0);
    while (ok) {
        stream.next_out = buffer;
        stream.avail_out = sizeof(buffer);
        result = inflate(&stream, Z_NO_FLUSH);
        size_t count = sizeof(buffer) - stream.avail_out;
        if ((result != Z_OK && result != Z_STREAM_END) || stream.total_out > expected ||
            fwrite(buffer, 1, count, out) != count) { ok = false; break; }
        crc = crc32(crc, buffer, count);
        if (result == Z_STREAM_END) break;
    }
    ok = ok && result == Z_STREAM_END && stream.avail_in == 0 &&
         stream.total_out == expected && crc == expected_crc;
    if (initialized) inflateEnd(&stream);
    if (ok && (fflush(out) || fsync(fileno(out)))) ok = false;
    if (fclose(out)) ok = false;
    if (!ok) { (void)unlink(part); return ESP_FAIL; }
    if (!lstat(target, &st)) { (void)unlink(part); return S_ISREG(st.st_mode) ? ESP_OK : ESP_ERR_INVALID_STATE; }
    if (errno != ENOENT || rename(part, target)) { (void)unlink(part); return ESP_FAIL; }
    return ESP_OK;
}

uint8_t *bundled_banner_png(size_t *size) {
    *size=0;
    uint8_t *data=malloc(BUNDLED_BANNER_SIZE);
    if(!data)return NULL;
    uLongf bytes=BUNDLED_BANNER_SIZE;
    if(uncompress(data,&bytes,bundled_banner_z,sizeof(bundled_banner_z))!=Z_OK||
       bytes!=BUNDLED_BANNER_SIZE||crc32(0,data,bytes)!=BUNDLED_BANNER_CRC){
        free(data);
        return NULL;
    }
    *size=bytes;
    return data;
}

esp_err_t bundled_assets_install(void) {
    struct stat st;
    if (stat("/sdcard", &st) || !S_ISDIR(st.st_mode)) return ESP_ERR_NOT_FOUND;
    if (mkdir(PICO_PICTURES_PATH, 0700) && errno != EEXIST) return ESP_FAIL;
    if (lstat(PICO_PICTURES_PATH, &st) || !S_ISDIR(st.st_mode)) return ESP_ERR_INVALID_STATE;
    esp_err_t banner=install_asset(PICO_BANNER_PATH,PICO_BANNER_PATH "/" PICO_BANNER_BUNDLED_NAME,
        PICO_BANNER_PATH "/." PICO_BANNER_BUNDLED_NAME ".part",bundled_banner_z,sizeof(bundled_banner_z),BUNDLED_BANNER_SIZE,BUNDLED_BANNER_CRC);
    // 老卡保留原默认壁纸，避免在其轮播集合中新增一张重复的内置图。
    // Keep the legacy default without injecting a duplicate into an existing rotation pool.
    esp_err_t wallpaper=ESP_OK;
    if (lstat(PICO_WALLPAPER_LEGACY_DEFAULT, &st) || !S_ISREG(st.st_mode) || st.st_size <= 0)
        wallpaper=install_asset(PICO_WALLPAPER_PATH,PICO_WALLPAPER_DEFAULT,
            PICO_WALLPAPER_PATH "/.默认壁纸.png.part",bundled_wallpaper_z,sizeof(bundled_wallpaper_z),BUNDLED_WALLPAPER_SIZE,BUNDLED_WALLPAPER_CRC);
    esp_err_t cover=install_asset(PICO_READING_COVERS_PATH,PICO_READING_COVERS_PATH "/" PICO_READING_COVER_BUNDLED_NAME,
        PICO_READING_COVERS_PATH "/." PICO_READING_COVER_BUNDLED_NAME ".part",bundled_reading_cover_z,
        sizeof(bundled_reading_cover_z),BUNDLED_READING_COVER_SIZE,BUNDLED_READING_COVER_CRC);
    if (banner != ESP_OK) return banner;
    return wallpaper != ESP_OK ? wallpaper : cover;
}
