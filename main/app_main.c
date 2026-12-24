/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 *
 * 只做开机装配：拉起板级硬件、读设置、定 VCOM、放开机图、开字体；
 * 未标定则先拦住进设定页。然后把控制权交给 app_loop。
 *
 * Boot wiring only: board init, settings, PMU RTC restore, VCOM, splash, fonts. If VCOM
 * is unset, the factory page blocks first. Then control goes to app_loop.
 */

#include <stdint.h>
#include <string.h>
#include <sys/time.h>

#include "app_loop.h"
#include "sleep_resume.h"
#include "app_content_open.h"
#include "esp_app_desc.h"
#include "esp_system.h"
#include "read_pico_sd.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "app_registry.h"
#include "app_first_setup.h"
#include "display.h"
#include "e0470_epaper_waveform.h"
#include "epd_highlevel.h"
#include "epdiy.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "ota_update.h"
#include "pmu_selftest.h"
#include "read_pico_board.h"
#include "read_pico_init.h"
#include "read_pico_pmu.h"
#include "read_pico_pmu_protocol.h"
#include "settings.h"
#include "shelf_perf.h"
#include "ttf_font.h"
#include "app_font_context.h"
#include "ui_font.h"
#include "ui_kit.h"
#include "ui_prepare_splash.h"
#include "vcom_setup.h"
#ifdef IFINK_WAKE_TIMING_TEST
#define WAKE_SCOPE SHELF_PERF_SCOPE
#else
#define WAKE_SCOPE(...) ((void)0)
#endif

#ifdef IFINK_WAKE_TONE_TEST
#include "read_pico_buzzer.h"
#endif

static const char* TAG = "read_pico";

#ifdef IFINK_WAKE_TONE_TEST
static bool is_key_resume_boot(bool pmu_ready) {
    if (!pmu_ready || !sleep_resume_pending()) return false;
    const pmu_snapshot_t *pmu = read_pico_pmu_get();
    enum { PMU_WAKE_REASON_KEY = 2 };
    return pmu && pmu->status_ok && pmu->wake_reason == PMU_WAKE_REASON_KEY;
}

static void mark_key_wake(void) {
    // 提示音用于录像与诊断对时。/ The tone aligns diagnostic recordings with the video.
    enum { WAKE_TONE_HZ = 2700, WAKE_TONE_MS = 80 };
    SHELF_PERF_SCOPE(tone, SP_WAKE_TONE, WAKE_TONE_MS, 0);
    tone.b = read_pico_buzzer_tone(WAKE_TONE_HZ, WAKE_TONE_MS);
}
#endif

static bool present_wake_notice(EpdiyHighlevelState *hl, uint8_t *fb) {
    SHELF_PERF_SCOPE(notice, SP_WAKE_NOTICE, 0, 0);
    const char *lines[] = {"if-ink OS", ui_i18n_english() ? "Starting…" : "启动中"};
    enum { FONT_SIZE = 36, LINE_STEP = 54 };
    const int cx = UI_LOCK_WIDTH / 2, cy = UI_LOCK_HEIGHT / 2;
    int baseline[2];
    for (int i = 0; i < 2; ++i) {
        int above = 0, below = 0;
        ui_font_measure_line_px(FONT_SIZE, lines[i], &above, &below);
        if (above + below <= 0) return false;
        baseline[i] = cy - LINE_STEP / 2 + i * LINE_STEP + (above - below) / 2;
    }
    const EpdRect area = {cx - 120, cy - 64, 240, 128};
    epd_fill_rect(area, UI_GRAY_WHITE, fb);
    for (int i = 0; i < 2; ++i)
        ui_font_draw_text_px(fb, cx, baseline[i], FONT_SIZE, lines[i],
                             EPD_DRAW_ALIGN_CENTER, UI_INK_BLACK, UI_INK_WHITE, false);
    // 此处已有校验过的壁纸参考；即使局刷失败，完整首帧也会重新清屏。
    // The validated wallpaper is our baseline. The first complete frame clears even after a failed hint.
    notice.a = 1;
    notice.b = update_display_area_diff_with(hl, &E0470_WAVEFORM, MODE_GL16, area);
    return notice.b == EPD_DRAW_SUCCESS;
}

// 主机上电会丢失系统时间；PMU 在主机断电后继续走时。先取实时值再恢复，
// 不使用启动时缓存的快照，以免将已经经过的开机耗时丢掉。
static void restore_time_from_pmu(void) {
    if (read_pico_pmu_cmd(PMU_CMD_TIME_GET, NULL, 0) != ESP_OK) return;
    const pmu_snapshot_t *pmu = read_pico_pmu_get();
    if (!pmu || !pmu->time_synced || pmu->unix_sec < 1704067200 || pmu->unix_sec > 4102444799U) return;
    struct timeval tv = {.tv_sec = (time_t)pmu->unix_sec, .tv_usec = 0};
    if (settimeofday(&tv, NULL) == 0) ESP_LOGI(TAG, "system clock restored from PMU");
}

#ifdef IFINK_RLE_BOOT_SPLASH
extern const uint8_t loading_4bpp_rle_start[] asm("_binary_loading_4bpp_rle_start");
extern const uint8_t loading_4bpp_rle_end[] asm("_binary_loading_4bpp_rle_end");

static bool decode_boot_splash(const uint8_t *packed,size_t length,uint8_t *output,size_t size) {
    if (length % 2 != 0) return false;
    size_t used = 0;
    for (size_t i = 0; i < length; i += 2) {
        const size_t count = packed[i];
        if (count == 0 || count > size - used) return false;
        memset(output + used,packed[i+1],count);
        used += count;
    }
    return used == size;
}
#else
extern const uint8_t loading_4bpp_bin_start[] asm("_binary_loading_4bpp_bin_start");
extern const uint8_t loading_4bpp_bin_end[] asm("_binary_loading_4bpp_bin_end");
#endif

// 已标定则开机读一次喂给 epdiy。未标定先用板级默认出开机图，随后拦住进标定页。
// Load VCOM once when set. Otherwise keep the board default for the splash,
// then gate into the setup page.
static esp_err_t resolve_vcom_at_boot(void) {
    int mv = 0;
    esp_err_t err = ESP_ERR_INVALID_STATE;
    for (int i = 0; i < 3; i++) {
        err = read_pico_pmu_vcom_get(&mv);
        if (err == ESP_OK) {
            epd_set_vcom((uint16_t)mv);
            ESP_LOGI(TAG, "panel VCOM loaded from PMU");
            return ESP_OK;
        }
        if (err == ESP_ERR_NOT_FOUND) break;
    }
    ESP_LOGW(TAG, "panel VCOM unavailable (%s); keeping board default", esp_err_to_name(err));
    return err;
}

// 开机全屏位图须匹配面板 4bpp 帧大小。/ The startup image must match the panel's 4bpp frame size.
static bool splash_matches_panel(void) {
#ifdef IFINK_RLE_BOOT_SPLASH
    return epd_rotated_display_width() == UI_LOCK_WIDTH && epd_rotated_display_height() == UI_LOCK_HEIGHT;
#else
    size_t loading_size = (size_t)(loading_4bpp_bin_end - loading_4bpp_bin_start);
    size_t expected = (size_t)epd_width() * epd_height() / 2;
    if (loading_size == expected) return true;
    ESP_LOGE(
        TAG, "Startup image size mismatch: got %u expected %u",
        (unsigned)loading_size, (unsigned)expected
    );
    return false;
#endif
}

static void draw_boot_splash(EpdiyHighlevelState *hl,uint8_t *framebuffer) {
#ifdef IFINK_RLE_BOOT_SPLASH
    // 差分缓冲此时尚未使用，解码后仍走同一条旋转绘制路径。
    // Borrow the idle difference buffer and keep the existing rotated blit.
    const size_t length = (size_t)(loading_4bpp_rle_end - loading_4bpp_rle_start);
    const size_t size = (size_t)epd_width() * epd_height() / 2;
    if (decode_boot_splash(loading_4bpp_rle_start,length,hl->difference_fb,size))
        ui_draw_full_image(framebuffer,hl->difference_fb);
    else ESP_LOGW(TAG,"Cannot decode startup image; continuing boot");
#else
    (void)hl;
    ui_draw_full_image(framebuffer,loading_4bpp_bin_start);
#endif
}

void app_main(void) {
    const esp_reset_reason_t reset_reason = esp_reset_reason();
#ifdef IFINK_WAKE_TIMING_TEST
    shelf_perf_init();
    shelf_perf_event(SP_WAKE_BOOT, reset_reason, (int)esp_timer_get_time(), 0, 0);
#endif
    {
        WAKE_SCOPE(settings, SP_WAKE_SETTINGS, 0, 0);
        app_settings_init();
        app_settings_begin_standard_font_setup();
        sleep_resume_init(esp_app_get_description()->app_elf_sha256,
                          reset_reason == ESP_RST_POWERON || reset_reason == ESP_RST_DEEPSLEEP);
    }
    read_pico_handle_t hw;
    {
        WAKE_SCOPE(board, SP_WAKE_BOARD, 0, 0);
        if (read_pico_init(&hw) != ESP_OK) return;
    }
#ifdef IFINK_WAKE_TONE_TEST
    if (is_key_resume_boot(hw.pmu_ready)) mark_key_wake();
#endif
    esp_err_t vcom_status;
    {
        WAKE_SCOPE(pmu, SP_WAKE_PMU, hw.pmu_ready, 0);
        if (hw.pmu_ready) restore_time_from_pmu();
        vcom_status = resolve_vcom_at_boot();
    }
    pmu_selftest_bind(hw.sensor);

    if (!splash_matches_panel()) return;

    EpdiyHighlevelState hl = hw.hl;
    uint8_t* framebuffer = hw.framebuffer;

    sleep_resume_target_t resume={0};
    bool restored=false;
    const bool show_upgrade = pico_ota_take_update_startup() && hw.touch_ready &&
                              vcom_status == ESP_OK && !app_settings_first_setup_pending();
    const bool resume_pending = !show_upgrade && vcom_status == ESP_OK && sleep_resume_pending();
    if(resume_pending){
        read_pico_sd_info_t card={0};
        {
            WAKE_SCOPE(sd_wait, SP_WAKE_SD_WAIT, 0, 0);
            for(unsigned wait=0;wait<150&&read_pico_sd_get_info(&card)==ESP_ERR_NOT_FINISHED;++wait)vTaskDelay(pdMS_TO_TICKS(20));
        }
        {
            WAKE_SCOPE(restore, SP_WAKE_RESTORE, card.mounted, 0);
            restored=card.present&&card.mounted&&sleep_resume_restore(framebuffer,hl.back_fb,(size_t)epd_width()*epd_height()/2,(unsigned)epd_get_rotation(),&resume);
        }
    }
#ifdef IFINK_WAKE_TIMING_TEST
    const pmu_snapshot_t *boot_pmu = hw.pmu_ready ? read_pico_pmu_get() : NULL;
    shelf_perf_event(SP_WAKE_RESUME_RESULT, resume_pending, restored, restored ? (int)resume.tab : -1,
                     boot_pmu && boot_pmu->status_ok ? boot_pmu->wake_reason : -1);
#endif
    int64_t home_wake_deadline_us = 0;
    int64_t upgrade_splash_shown_us = 0;
    if (restored) {
        enum { HOME_WAKE_PREPARE_US = 2500000 };
        if (hw.touch_ready && present_wake_notice(&hl, framebuffer))
            home_wake_deadline_us = esp_timer_get_time() + HOME_WAKE_PREPARE_US;
        display_resume_clean_next();
    } else {
        WAKE_SCOPE(splash, SP_WAKE_SPLASH, 0, 0);
        epd_poweron();
        read_pico_i2c_census_take();
        if (epd_clear()) {
            epd_hl_set_all_white(&hl);
            if (show_upgrade) ui_prepare_splash_draw(framebuffer, esp_app_get_description()->version);
            else draw_boot_splash(&hl,framebuffer);
            enum EpdDrawError draw = update_display_from_white(&hl);
            guard_draw_result(&hl, draw);
            if (show_upgrade && draw == EPD_DRAW_SUCCESS)
                upgrade_splash_shown_us = esp_timer_get_time();
        } else {
            display_resume_clean_next();
        }
    }
    const app_desc_t *first=app_home_page();
    bool reader_resume=restored&&resume.path[0];
    {
        WAKE_SCOPE(font, SP_WAKE_FONT, reader_resume, 0);
        if(reader_resume){
            (void)ttf_font_open_builtin();
            if(app_book_request_open(resume.path))first=app_at(1);
            else {reader_resume=false;app_font_activate_system();}
        }else app_font_activate_system();
    }

    if (!hw.touch_ready) {
        ESP_LOGE(TAG, "No touch controller, UI cannot run");
        display_poweroff();
        if (pico_ota_needs_boot_check()) (void)pico_ota_reject_running();
        return;
    }

    if (vcom_status == ESP_ERR_NOT_FOUND) {
        vcom_setup_run(&hl, framebuffer, hw.touch);
    }

    if (app_settings_first_setup_pending()) {
        first = &app_first_setup;
        reader_resume = false;
        app_font_activate_system();
    }

    app_loop_run(&(app_loop_config_t){
        .hl = &hl,
        .fb = framebuffer,
        .acc = hw.sensor,
        .tp = hw.touch,
        .sensor_ready = hw.sensor_ready,
        // 正式固件始终进入产品首页；工厂自检不再进入用户导航。
        // Production firmware always enters the product home; factory diagnostics stay outside user navigation.
        .first_app = first,
        .reader_resume = reader_resume,
        .home_wake_deadline_us = home_wake_deadline_us,
        .upgrade_splash_shown_us = upgrade_splash_shown_us,
    });
}
