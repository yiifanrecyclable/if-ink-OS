/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 *
 * 刷屏出口：按模式推屏、HV 轨空闲下电、pclk 欠载回退。
 *
 * Present path: push by mode, drop HV rails on idle, fall back pclk on
 * underrun.
 */

#include "display.h"
#include "display_profiles.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "app_config.h"
#include "e0470_epaper_waveform.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "read_pico_board.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#if defined(IFINK_WAKE_TIMING_TEST) || defined(IFINK_NAV_REFRESH_TRACE)
#include "shelf_perf.h"
#endif
#ifdef IFINK_NAV_REFRESH_TRACE
#include "display_nav_trace.h"
#endif

// 刷屏、驱动释放和空闲断电共享递归锁，复合输出在最后才交还。/ Serialize scans, drive release and idle poweroff across composite outputs.
static StaticSemaphore_t s_output_lock_storage;
static SemaphoreHandle_t s_output_lock;
static portMUX_TYPE s_output_init = portMUX_INITIALIZER_UNLOCKED;
static SemaphoreHandle_t display_guard_begin(void) {
    portENTER_CRITICAL(&s_output_init);
    if (!s_output_lock) s_output_lock=xSemaphoreCreateRecursiveMutexStatic(&s_output_lock_storage);
    portEXIT_CRITICAL(&s_output_init);
    xSemaphoreTakeRecursive(s_output_lock,portMAX_DELAY);
    return s_output_lock;
}
static void display_guard_end(SemaphoreHandle_t *lock) { xSemaphoreGiveRecursive(*lock); }
#define DISPLAY_GUARD SemaphoreHandle_t output_guard __attribute__((cleanup(display_guard_end)))=display_guard_begin()

void display_flash_begin(void) { (void)display_guard_begin(); }
void display_flash_end(void) { xSemaphoreGiveRecursive(s_output_lock); }

static const char* TAG = "read_pico";
static bool s_bulk_io;
static bool s_resume_clean;
static bool s_navigation_clean;
static EpdRect s_old_content[DISPLAY_CONTENT_REGION_MAX];
static unsigned s_old_content_count;
static bool s_landscape_water_interrupted;
static int s_pclk_mhz = DISPLAY_PCLK_DEFAULT_MHZ;

void display_resume_clean_next(void) { DISPLAY_GUARD; s_resume_clean=true; }
bool display_resume_clean_pending(void) { DISPLAY_GUARD; return s_resume_clean; }
void display_navigation_clean_next(void) { DISPLAY_GUARD; s_navigation_clean = true; }
#ifdef IFINK_NAV_HEATMAP_WHITE
void display_capture_home_heatmap(EpdiyHighlevelState *hl, EpdRect cell, int x_step, int y_step,
                                  int columns, int rows) {
    DISPLAY_GUARD;
    if (!s_resume_clean)
        e0470_capture_home_heatmap(hl, cell, x_step, y_step, columns, rows);
}

void display_discard_home_heatmap(void) {
    DISPLAY_GUARD;
    e0470_discard_home_heatmap();
}
#endif
void display_content_cleanup_next(const EpdRect* old_regions, unsigned count) {
    DISPLAY_GUARD;
    if (!old_regions || count > DISPLAY_CONTENT_REGION_MAX) return;
    for (unsigned i = 0; i < count; ++i) s_old_content[i] = old_regions[i];
    s_old_content_count = count;
}

void display_set_bulk_io(bool active) {
    DISPLAY_GUARD;
    s_bulk_io = active;
    ESP_LOGI(TAG, "bulk I/O scan margin %s", active ? "on" : "off");
}

// HV 轨道空闲多久才断电。断电要等 500ms 放电，再上电又要几十毫秒，
// 所以连续操作期间一直保持常开，只有真的没人动才关掉省电并卸掉 VCOM。
// How long HV rails stay up when idle. Power-off waits 500 ms to discharge,
// and power-on takes tens of ms, so keep them on during a burst of work and
// drop them — and VCOM — only when nothing is happening.
#define RAILS_IDLE_TIMEOUT_MS 8000

// 0 表示轨道已断电；否则是到期时间（ms），到点后主循环断电。
// 0 means the rails are off; otherwise a deadline (ms) after which the loop powers them down.
static int64_t rails_deadline_ms;
static int64_t drive_release_retry_ms;

void display_poweroff(void) {
    DISPLAY_GUARD;
    for(unsigned attempt=0;attempt<3;++attempt){
        if(read_pico_epd_release_drive())break;
        if(attempt<2)vTaskDelay(pdMS_TO_TICKS(5));
    }
    rails_deadline_ms=drive_release_retry_ms=0;
    for (unsigned attempt = 0; attempt < 3; ++attempt) {
        epd_poweroff();
        if (!read_pico_rails_on()) return;
        if (attempt < 2) vTaskDelay(pdMS_TO_TICKS(50));
    }
    ESP_LOGW(TAG, "panel power-off could not be confirmed");
}

void rails_keepalive(void) {
    DISPLAY_GUARD;
    drive_release_retry_ms = read_pico_epd_release_drive() ? 0 : esp_timer_get_time()/1000+50;
    rails_deadline_ms = esp_timer_get_time() / 1000 + RAILS_IDLE_TIMEOUT_MS;
}

void rails_idle_check(int64_t now_ms) {
    DISPLAY_GUARD;
    if(drive_release_retry_ms && now_ms>=drive_release_retry_ms)
        drive_release_retry_ms=read_pico_epd_release_drive()?0:now_ms+50;
    if (rails_deadline_ms != 0 && now_ms >= rails_deadline_ms) {
        rails_deadline_ms = 0;
        drive_release_retry_ms = 0;
        display_poweroff();
    }
}

// 20 相完整/原厂 DU 按厂家时序走 FULL；只有触摸笔迹用的 8 帧跟随 DU 走 FAST。
// 20-phase full / vendor DU uses FULL timing; the 8-frame FOLLOW DU used for ink trails uses FAST.
static void use_scan_for(const EpdWaveform* waveform, enum EpdDrawMode mode) {
    const bool fast = (mode & 0xF) == MODE_DU && waveform == &E0470_FOLLOW_WAVEFORM;
    read_pico_epd_use_scan(fast ? READ_PICO_EPD_SCAN_FAST : READ_PICO_EPD_SCAN_FULL);
    // 高层刷新保持整屏扫描；两条63行可用队列在第127行入队前启动。
    // High-level updates scan the full panel; two 63-slot queues start before line 127 is enqueued.
    epd_lcd_set_prefill_lines(s_bulk_io ? 127 : (fast ? 64 : 32));
}

// 自上次整屏 GC16 以来的整页差分次数。局部反馈不计数，否则菜单按压几次就会触发黑白全刷。
// Whole-page differentials since the last full GC16. Local feedback is excluded so a few taps cannot trigger flashing.
static int s_page_refreshes;

#ifdef IFINK_NAV_REFRESH_TRACE
enum {
    TRACE_NORMAL, TRACE_PERIODIC, TRACE_HOME, TRACE_EXPLICIT, TRACE_RESUME,
    TRACE_UNDERRUN, TRACE_SCAN_FAILURE, TRACE_NO_PHASES, TRACE_INVALID_CROP,
    TRACE_FOOTER, TRACE_COVER, TRACE_DEPARTURE, TRACE_UNCHANGED
};
enum {
    TRACE_GL16_DIFF, TRACE_GL16_ALL, TRACE_GC16_FULL, TRACE_GC16_BODY,
    TRACE_GC16_FOOTER, TRACE_GC16_COVER, TRACE_GC16_DEPARTURE, TRACE_GC16_FACTORY, TRACE_SKIP,
    TRACE_GL16_BODY
};
static void trace_plan(int reason, int profile, EpdRect area) {
    shelf_perf_event(SP_REFRESH_PLAN, reason, profile, area.y, area.height);
    shelf_perf_event(SP_REFRESH_STATE, s_page_refreshes, s_pclk_mhz, area.x, area.width);
}
void display_trace_timing(int engine, int diff_us, int scan_us, int copy_us) {
    shelf_perf_event(SP_REFRESH_TIMING, engine, diff_us, scan_us, copy_us);
}
void display_trace_diff(int changed_width, int changed_height, int phases, int result) {
    shelf_perf_event(SP_REFRESH_DIFF, changed_width, changed_height, phases, result);
}
#ifdef IFINK_NAV_HEATMAP_WHITE
void display_trace_heatmap_white(unsigned pixels, int phase, int phases, int result) {
    shelf_perf_event(SP_REFRESH_HEATMAP_WHITE, (int)pixels, phase, phases, result);
}
#endif
#define TRACE_PLAN(...) trace_plan(__VA_ARGS__)
#else
#define TRACE_PLAN(...) ((void)0)
#endif
#define DISPLAY_SCREEN ((EpdRect){0, 0, 684, 1216})

static enum EpdDrawError present_after_clear(EpdiyHighlevelState *hl) {
    if (!epd_clear()) {
        s_resume_clean = true;
        return EPD_DRAW_POWER_FAILED;
    }
    return epd_hl_update_screen_from_white(hl, MODE_GC16, 25);
}

// 唤醒只在目标页画好后统一清屏并建立白底参考，不把壁纸或半途擦白当成当前页。
// After wake, clean only once the complete target is drawn and establish a white baseline instead of reusing wallpaper state.
static enum EpdDrawError resume_clean(EpdiyHighlevelState *hl) {
#ifdef IFINK_NAV_HEATMAP_WHITE
    e0470_discard_home_heatmap();
#endif
    TRACE_PLAN(TRACE_RESUME, TRACE_GC16_FULL, DISPLAY_SCREEN);
    use_scan_for(&E0470_FULL_WAVEFORM,MODE_GC16);
#ifdef IFINK_WAKE_TIMING_TEST
    shelf_perf_span_t clear = shelf_perf_begin(SP_WAKE_CLEAR, 0, 0);
#endif
    epd_poweron();epd_hl_waveform(hl,&E0470_FULL_WAVEFORM);
    const bool cleared = epd_clear();
#ifdef IFINK_WAKE_TIMING_TEST
    shelf_perf_end(&clear);
    shelf_perf_span_t output = shelf_perf_begin(SP_WAKE_OUTPUT, 0, 0);
#endif
    enum EpdDrawError result = cleared ? epd_hl_update_screen_from_white(hl, MODE_GC16, 25)
                                      : EPD_DRAW_POWER_FAILED;
#ifdef IFINK_WAKE_TIMING_TEST
    output.b = result;
    shelf_perf_end(&output);
#endif
    if(result & EPD_DRAW_EMPTY_LINE_QUEUE){
        TRACE_PLAN(TRACE_UNDERRUN, TRACE_GC16_FULL, DISPLAY_SCREEN);
        s_pclk_mhz=DISPLAY_PCLK_SAFE_MHZ;read_pico_epd_set_pclk(DISPLAY_PCLK_SAFE_MHZ);
#ifdef IFINK_WAKE_TIMING_TEST
        SHELF_PERF_SCOPE(retry, SP_WAKE_OUTPUT, 1, 0);
#endif
        result=present_after_clear(hl);
#ifdef IFINK_WAKE_TIMING_TEST
        retry.b = result;
#endif
    }
    if(result==EPD_DRAW_SUCCESS){s_resume_clean=false;s_navigation_clean=false;s_old_content_count=0;}
    s_page_refreshes=0;
    epd_hl_waveform(hl,&E0470_WAVEFORM);rails_keepalive();return result;
}

// 所有按 fb 刷屏的出口都经这里。GL16 必须全像素（白底补 1 帧靠它打到）。
// 整页差分刷攒够 APP_UI_GC16_EVERY 次就把这一次升为全像素 GC16：区域、fb 都不变，只换模式，
// 屏上内容仍由 fb 决定，不会丢；全像素是为了让未变化像素也过一遍 LUT，否则压不掉灰底。
// 跟随 DU 波形只有 DU 一张表，不计数也不升级。
// Every fb present goes through here. GL16 must be full-pixel (the extra white
// frame depends on that). After APP_UI_GC16_EVERY whole-page updates, this one is
// promoted to full-pixel GC16: area and fb stay the same, only the mode
// changes, so content is not lost. Full-pixel is so unchanged pixels also run
// the LUT; otherwise the gray floor will not clear. FOLLOW DU has only a DU
// table and does not count or promote.
static enum EpdDrawError hl_update(
    EpdiyHighlevelState* hl, const EpdWaveform* waveform, enum EpdDrawMode mode, bool full,
    const EpdRect* area, bool allow_gl16_diff
) {
    if(s_resume_clean)return resume_clean(hl);
    full = full || ((mode & 0xF) == MODE_GL16 && !allow_gl16_diff);
    if (waveform != &E0470_FOLLOW_WAVEFORM && area == NULL) {
        if ((mode & 0xF) == MODE_GC16) {
            s_page_refreshes = 0;
        } else if (APP_UI_GC16_EVERY > 0 && ++s_page_refreshes >= APP_UI_GC16_EVERY) {
            TRACE_PLAN(TRACE_PERIODIC, TRACE_GC16_FACTORY, DISPLAY_SCREEN);
            s_page_refreshes = 0;
            mode = (enum EpdDrawMode)((mode & ~0xF) | MODE_GC16);
            full = true;
            ESP_LOGI(TAG, "promote to GC16 after %d page transitions", APP_UI_GC16_EVERY);
        }
    }
    if (area != NULL) {
        return full ? epd_hl_update_area_full(hl, mode, 25, *area)
                    : epd_hl_update_area(hl, mode, 25, *area);
    }
    return full ? epd_hl_update_screen_full(hl, mode, 25) : epd_hl_update_screen(hl, mode, 25);
}

enum EpdDrawError update_display_mode(
    EpdiyHighlevelState* hl, enum EpdDrawMode mode
) {
    DISPLAY_GUARD;
    use_scan_for(&E0470_WAVEFORM, mode);
    epd_poweron();
    enum EpdDrawError result = hl_update(hl, &E0470_WAVEFORM, mode, false, NULL, false);
    rails_keepalive();
    return result;
}

enum EpdDrawError update_display_mode_diff(
    EpdiyHighlevelState* hl, enum EpdDrawMode mode
) {
    DISPLAY_GUARD;
    use_scan_for(&E0470_WAVEFORM, mode);
    epd_poweron();
    enum EpdDrawError result = hl_update(hl, &E0470_WAVEFORM, mode, false, NULL, true);
    rails_keepalive();
    return result;
}

enum EpdDrawError update_display_fast_page(EpdiyHighlevelState* hl) {
    DISPLAY_GUARD;
    if (APP_UI_FAST_GC16_EVERY > 0 && ++s_page_refreshes >= APP_UI_FAST_GC16_EVERY) {
        TRACE_PLAN(TRACE_PERIODIC, TRACE_GC16_FACTORY, DISPLAY_SCREEN);
        s_page_refreshes = 0;
        use_scan_for(&E0470_WAVEFORM, MODE_GC16);
        epd_poweron();
        enum EpdDrawError result = epd_hl_update_screen_full(hl, MODE_GC16, 25);
        rails_keepalive();
        ESP_LOGI(TAG, "fast navigation cleanup after %d transitions", APP_UI_FAST_GC16_EVERY);
        return result;
    }
    use_scan_for(&E0470_WAVEFORM, MODE_GL16);
    epd_poweron();
    epd_hl_waveform(hl, &E0470_WAVEFORM);
    // 间隔性驱动未变化区域，减少跨页白底与细线累积残影，不插入第二次刷新。
    // Periodically drive unchanged areas to reduce old-page ghosts without a second repaint.
    const bool settle = APP_UI_FAST_GL16_SETTLE_EVERY > 0 &&
                        s_page_refreshes % APP_UI_FAST_GL16_SETTLE_EVERY == 0;
    TRACE_PLAN(TRACE_NORMAL, settle ? TRACE_GL16_ALL : TRACE_GL16_DIFF, DISPLAY_SCREEN);
    enum EpdDrawError result = settle ? epd_hl_update_screen_full(hl, MODE_GL16, 25)
                                      : epd_hl_update_screen(hl, MODE_GL16, 25);
    rails_keepalive();
    return result;
}

enum EpdDrawError update_display_from_white_with(
    EpdiyHighlevelState* hl, const EpdWaveform* waveform, enum EpdDrawMode mode
) {
    DISPLAY_GUARD;
    use_scan_for(waveform, mode);
    epd_poweron();
    epd_hl_waveform(hl, waveform);
    enum EpdDrawError result = epd_hl_update_screen_from_white(hl, mode, 25);
    epd_hl_waveform(hl, &E0470_WAVEFORM);
    s_page_refreshes = 0;
    rails_keepalive();
    return result;
}

enum EpdDrawError update_display_from_white(EpdiyHighlevelState* hl) {
    DISPLAY_GUARD;
    return update_display_from_white_with(hl, &E0470_WAVEFORM, MODE_GC16);
}

enum EpdDrawError update_display_white(EpdiyHighlevelState* hl) {
    DISPLAY_GUARD;
    epd_hl_set_all_white(hl);
    return update_display_full(hl);
}

static bool s_white_exit;

void display_hold_white_exit(bool hold) {
    DISPLAY_GUARD;
    s_white_exit = hold;
}

bool display_take_white_exit(void) {
    DISPLAY_GUARD;
    const bool hold = s_white_exit;
    s_white_exit = false;
    return hold;
}

static enum EpdDrawError display_full(EpdiyHighlevelState* hl) {
#ifdef IFINK_NAV_HEATMAP_WHITE
    e0470_discard_home_heatmap();
#endif
    use_scan_for(&E0470_WAVEFORM, MODE_GC16);
    epd_poweron();
    enum EpdDrawError result = hl_update(hl, &E0470_WAVEFORM, MODE_GC16, true, NULL, false);
    if (result == EPD_DRAW_SUCCESS) {s_navigation_clean = false; s_old_content_count = 0;}
    rails_keepalive();
    return result;
}

enum EpdDrawError update_display_full(EpdiyHighlevelState* hl) {
    DISPLAY_GUARD;
    if (!s_resume_clean) TRACE_PLAN(TRACE_EXPLICIT, TRACE_GC16_FACTORY, DISPLAY_SCREEN);
    return display_full(hl);
}

enum EpdDrawError update_display_image_gray(EpdiyHighlevelState* hl) {
    DISPLAY_GUARD;
    // 图片保留十六级原始灰阶；白底和完整 48 相波形稳定呈现层次。
    // Images keep sixteen source grays; a white baseline and the full 48-phase table preserve tones.
    use_scan_for(&E0470_FULL_WAVEFORM, MODE_GC16);
    epd_poweron();
    epd_hl_waveform(hl, &E0470_FULL_WAVEFORM);
    enum EpdDrawError result = present_after_clear(hl);
    epd_hl_waveform(hl, &E0470_WAVEFORM);
    s_page_refreshes = 0;
    rails_keepalive();
    return result;
}

static enum EpdDrawError display_home_clean(EpdiyHighlevelState* hl){
#ifdef IFINK_NAV_HEATMAP_WHITE
    e0470_discard_home_heatmap();
#endif
    if(s_resume_clean)return resume_clean(hl);
    use_scan_for(&E0470_FULL_WAVEFORM,MODE_GC16);
    epd_poweron();
    // 强刷覆盖主体与底栏，不增加第二轮扫描。/ Clean body and footer without a second scan.
    enum EpdDrawError result=e0470_update_navigation_clean(hl,(EpdRect){0,0,684,1216},(EpdRect){0,1136,684,80});
    if(result==EPD_DRAW_NO_PHASES_AVAILABLE){
        TRACE_PLAN(TRACE_NO_PHASES, TRACE_GC16_FULL, DISPLAY_SCREEN);
        epd_hl_waveform(hl,&E0470_FULL_WAVEFORM);
        result=epd_hl_update_screen_full(hl,MODE_GC16,25);
    }else if(result!=EPD_DRAW_SUCCESS){
        TRACE_PLAN(result & EPD_DRAW_EMPTY_LINE_QUEUE ? TRACE_UNDERRUN : TRACE_SCAN_FAILURE,
                   TRACE_GC16_FULL, DISPLAY_SCREEN);
        if(result & EPD_DRAW_EMPTY_LINE_QUEUE){
            s_pclk_mhz=DISPLAY_PCLK_SAFE_MHZ;read_pico_epd_set_pclk(DISPLAY_PCLK_SAFE_MHZ);
        }
        epd_hl_waveform(hl,&E0470_FULL_WAVEFORM);
        result=present_after_clear(hl);
    }
    s_page_refreshes=0;
    if (result == EPD_DRAW_SUCCESS) {s_navigation_clean = false; s_old_content_count = 0;}
    else s_resume_clean = true;
    ESP_LOGI(TAG, "navigation and body cleanup result=%d", result);
    epd_hl_waveform(hl,&E0470_WAVEFORM);rails_keepalive();return result;
}

enum EpdDrawError update_display_home_clean(EpdiyHighlevelState* hl, bool home_setting) {
    DISPLAY_GUARD;
#ifndef IFINK_NAV_REFRESH_TRACE
    (void)home_setting;
#endif
    if (!s_resume_clean) TRACE_PLAN(home_setting ? TRACE_HOME : TRACE_EXPLICIT, TRACE_GC16_FULL, DISPLAY_SCREEN);
    return display_home_clean(hl);
}

// 指定波形整屏刷一次，刷完把默认波形装回去。用来 A/B 两条灰阶表。
// Present the whole screen with a given waveform, then restore the default. Used to A/B two gray tables.
enum EpdDrawError update_display_with(
    EpdiyHighlevelState* hl, const EpdWaveform* waveform, enum EpdDrawMode mode
) {
    DISPLAY_GUARD;
    use_scan_for(waveform, mode);
    epd_poweron();
    epd_hl_waveform(hl, waveform);
    enum EpdDrawError result = hl_update(hl, waveform, mode, false, NULL, false);
    epd_hl_waveform(hl, &E0470_WAVEFORM);
    rails_keepalive();
    return result;
}

bool display_area_changed(const EpdiyHighlevelState* hl, EpdRect physical) {
    DISPLAY_GUARD;
    const int stride = epd_width() / 2;
    const int right = physical.x + physical.width;
    const int first = (physical.x + 1) / 2, end = right / 2;
    for (int y = physical.y; y < physical.y + physical.height; ++y) {
        const size_t offset = (size_t)y * stride + first;
        if ((physical.x & 1) && ((hl->front_fb[offset-1]^hl->back_fb[offset-1])&0xf0)) return true;
        if (end > first && memcmp(hl->front_fb + offset, hl->back_fb + offset, end-first)) return true;
        const size_t last = (size_t)y * stride + end;
        if ((right & 1) && ((hl->front_fb[last]^hl->back_fb[last])&0x0f)) return true;
    }
    return false;
}

enum EpdDrawError update_display_reader_area(EpdiyHighlevelState* hl, const EpdWaveform* waveform,
                                             enum EpdDrawMode mode, EpdRect area, bool full) {
    DISPLAY_GUARD;
    if (s_resume_clean) return resume_clean(hl);
    use_scan_for(waveform, mode);
    epd_poweron();
    epd_hl_waveform(hl, waveform);
    enum EpdDrawError result = epd_hl_update_area_exact(hl, mode, 25, area, full);
    epd_hl_waveform(hl, &E0470_WAVEFORM);
    rails_keepalive();
    return result;
}

enum EpdDrawError update_display_reader_status(EpdiyHighlevelState* hl,EpdRect strip) {
    DISPLAY_GUARD;
    return update_display_reader_area(hl,display_natural_waveform(),MODE_GL16,strip,false);
}

enum EpdDrawError update_display_area_with(
    EpdiyHighlevelState* hl, const EpdWaveform* waveform, enum EpdDrawMode mode,
    EpdRect area
) {
    DISPLAY_GUARD;
    use_scan_for(waveform, mode);
    epd_poweron();
    epd_hl_waveform(hl, waveform);
    enum EpdDrawError result = hl_update(hl, waveform, mode, false, &area, false);
    epd_hl_waveform(hl, &E0470_WAVEFORM);
    rails_keepalive();
    return result;
}

enum EpdDrawError update_display_area_diff_with(
    EpdiyHighlevelState* hl, const EpdWaveform* waveform, enum EpdDrawMode mode,
    EpdRect area
) {
    DISPLAY_GUARD;
    use_scan_for(waveform, mode);
    epd_poweron();
    epd_hl_waveform(hl, waveform);
    enum EpdDrawError result = hl_update(hl, waveform, mode, false, &area, true);
    epd_hl_waveform(hl, &E0470_WAVEFORM);
    rails_keepalive();
    return result;
}

enum EpdDrawError update_display_area_full_with(
    EpdiyHighlevelState* hl, const EpdWaveform* waveform, enum EpdDrawMode mode,
    EpdRect area
) {
    DISPLAY_GUARD;
    use_scan_for(waveform, mode);
    epd_poweron();
    epd_hl_waveform(hl, waveform);
    enum EpdDrawError result = hl_update(hl, waveform, mode, true, &area, false);
    epd_hl_waveform(hl, &E0470_WAVEFORM);
    rails_keepalive();
    return result;
}

enum EpdDrawError update_display_water_turn(EpdiyHighlevelState* hl, EpdRect area,
                                             e0470_turn_dir_t dir, bool landscape) {
    DISPLAY_GUARD;
    if (s_resume_clean) return resume_clean(hl);
    if (landscape && s_landscape_water_interrupted)
        return update_display_area_diff_with(hl, &E0470_WAVEFORM, MODE_GL16, area);
    // 只在阅读页显式调用；普通页面仍走原刷新路径。
    // Only the reader calls this path; ordinary pages keep their existing refresh policy.
    read_pico_epd_use_scan(landscape ? READ_PICO_EPD_SCAN_FULL : READ_PICO_EPD_SCAN_FAST);
    epd_lcd_set_prefill_lines(landscape || s_bulk_io ? 127 : 64);
    epd_poweron();
    enum EpdDrawError result = e0470_page_turn_with_waveform(hl, area, dir, display_text_waveform());
    use_scan_for(&E0470_WAVEFORM, MODE_GL16);
    rails_keepalive();
    if (result == EPD_DRAW_SUCCESS) {
        // 竖屏未对齐的边缘尚未驱动；只补推仍有差异的像素。
        // The unaligned portrait edges are still pending; settle only actual differences.
        if (!landscape && ((area.y | (area.y + area.height)) & 15))
            return update_display_reader_area(hl, &E0470_WAVEFORM, MODE_GL16, area, false);
        return result;
    }
    if (result == EPD_DRAW_NO_PHASES_AVAILABLE) {
        ESP_LOGW(TAG, "water turn phases unavailable; use regular GL16");
        if (landscape) return update_display_area_diff_with(hl, &E0470_WAVEFORM, MODE_GL16, area);
        return update_display_area_with(hl, &E0470_WAVEFORM, MODE_GL16, area);
    }
    // 中断可能把物理屏留在半途。清屏后按目标 front 重建整屏基准。
    // An interrupted scan may leave intermediate pixels. Rebuild the whole baseline from white.
    if (landscape) s_landscape_water_interrupted = true;
    if (result & EPD_DRAW_EMPTY_LINE_QUEUE) {
        s_pclk_mhz = DISPLAY_PCLK_SAFE_MHZ;
        read_pico_epd_set_pclk(DISPLAY_PCLK_SAFE_MHZ);
    }
    use_scan_for(&E0470_WAVEFORM, MODE_GC16);
    enum EpdDrawError recovered = present_after_clear(hl);
    if (recovered != EPD_DRAW_SUCCESS) s_resume_clean = true;
    s_page_refreshes = 0;
    rails_keepalive();
    ESP_LOGW(TAG, "water turn failed (%d), recovery=%d", result, recovered);
    return recovered;
}

// 供数不足时的兜底：把频率退回安全值，整屏白一次，让后面的差分刷有干净参考帧。
// Underrun fallback: drop to the safe clock and wipe the panel white so later differentials have a clean reference.
int display_pclk_mhz(void) { return s_pclk_mhz; }

void guard_draw_result(EpdiyHighlevelState* hl, enum EpdDrawError result) {
    DISPLAY_GUARD;
    if (result & EPD_DRAW_POWER_FAILED) {
        s_resume_clean = true;
        rails_keepalive();
        return;
    }
    if (!(result & EPD_DRAW_EMPTY_LINE_QUEUE)) return;
    TRACE_PLAN(TRACE_UNDERRUN, TRACE_GC16_FACTORY, DISPLAY_SCREEN);
    s_pclk_mhz = DISPLAY_PCLK_SAFE_MHZ;
    read_pico_epd_set_pclk(DISPLAY_PCLK_SAFE_MHZ);
    use_scan_for(&E0470_WAVEFORM, MODE_GC16);
    epd_poweron();
    // 清物理屏后仅重置旧帧基准，保留目标页；否则局部刷新会留下整页白屏。
    // Reset only the old-frame baseline after clearing; preserving the target prevents blank pages after partial updates.
    if (present_after_clear(hl) != EPD_DRAW_SUCCESS) s_resume_clean = true;
    s_page_refreshes = 0;
    rails_keepalive();
    ESP_LOGW(TAG, "line queue underrun, pclk back to %d MHz", DISPLAY_PCLK_SAFE_MHZ);
}

enum EpdDrawError update_display_natural_page(EpdiyHighlevelState *hl,EpdRect art){
    DISPLAY_GUARD;
    if(APP_UI_FAST_GC16_EVERY>0 && ++s_page_refreshes>=APP_UI_FAST_GC16_EVERY) {
        if (!s_resume_clean) TRACE_PLAN(TRACE_PERIODIC, TRACE_GC16_FACTORY, DISPLAY_SCREEN);
        return display_full(hl);
    }
    TRACE_PLAN(TRACE_NORMAL, TRACE_GL16_DIFF, DISPLAY_SCREEN);
    if(art.height<=0)art=(EpdRect){0,0,684,1216};
    use_scan_for(&E0470_WAVEFORM,MODE_GL16);
    epd_poweron();
    enum EpdDrawError err=e0470_update_regions(hl,(EpdRect){0,0,684,1216},art,
        display_natural_waveform(),art.y==0&&art.height==1216?display_natural_waveform():display_art_waveform(),MODE_GL16);
    if(err==EPD_DRAW_NO_PHASES_AVAILABLE){
        TRACE_PLAN(TRACE_NO_PHASES, TRACE_GL16_ALL, DISPLAY_SCREEN);
        epd_hl_waveform(hl,&E0470_WAVEFORM);err=epd_hl_update_screen_full(hl,MODE_GL16,25);
    }else if(err!=EPD_DRAW_SUCCESS && !(err & EPD_DRAW_POWER_FAILED)){
        TRACE_PLAN(err & EPD_DRAW_EMPTY_LINE_QUEUE ? TRACE_UNDERRUN : TRACE_SCAN_FAILURE,
                   TRACE_GC16_FULL, DISPLAY_SCREEN);
        // 中途失败不可对未知物理状态继续差分，恢复完整目标，含灰底导航。/ An interrupted scan needs a known baseline and a complete target, including navigation.
        epd_hl_waveform(hl,&E0470_FULL_WAVEFORM);
        err=present_after_clear(hl);
    }
    epd_hl_waveform(hl,&E0470_WAVEFORM);rails_keepalive();return err;
}

static enum EpdDrawError display_navigation_page(EpdiyHighlevelState* hl, EpdRect art,
    EpdRect navigation, bool shelf_entry, const EpdRect* covers, unsigned cover_count,
    bool content_turn, bool root_page, EpdRect midtone) {
    DISPLAY_GUARD;
    if(s_resume_clean)return resume_clean(hl);
    const bool page = navigation.height > 0;
    const bool departing_page = page && s_old_content_count > 0;
    const bool departure = departing_page || content_turn;
    if (departing_page) {
        covers = s_old_content;
        cover_count = s_old_content_count;
    }
    const bool clean_navigation = page && s_navigation_clean;
#ifdef IFINK_NAV_SKIP_UNCHANGED
    // An identical ordinary frame needs neither panel power nor a periodic-cleanup count.
    if (page && !shelf_entry && !departure && !clean_navigation && hl && hl->front_fb && hl->back_fb &&
        memcmp(hl->front_fb, hl->back_fb, (size_t)(epd_width() / 2) * epd_height()) == 0) {
        TRACE_PLAN(TRACE_UNCHANGED, TRACE_SKIP, DISPLAY_SCREEN);
#ifdef IFINK_NAV_REFRESH_TRACE
        display_trace_diff(0, 0, 0, EPD_DRAW_SUCCESS);
#endif
        return EPD_DRAW_SUCCESS;
    }
#endif
#ifndef IFINK_NAV_REGIONAL_CLEAN
    (void)root_page;
#endif
#ifdef IFINK_NAV_PERIODIC_SETTLE
    (void)root_page;
#endif
    bool clean_body = false;
    if (page && APP_UI_FAST_GC16_EVERY > 0) {
        if (s_page_refreshes < APP_UI_FAST_GC16_EVERY) ++s_page_refreshes;
        if (!shelf_entry && !departure && s_page_refreshes >= APP_UI_FAST_GC16_EVERY) {
#if defined(IFINK_NAV_PERIODIC_SETTLE)
            clean_body = !clean_navigation;
#elif defined(IFINK_NAV_REGIONAL_CLEAN)
            // 先恢复缺失底栏，下一次普通切页再清主体。/ Restore the footer before spending the periodic cleanup on the body.
            if (root_page) clean_body = !clean_navigation;
            else {
                TRACE_PLAN(TRACE_PERIODIC, TRACE_GC16_FULL, DISPLAY_SCREEN);
                return display_home_clean(hl);
            }
#else
            TRACE_PLAN(TRACE_PERIODIC, TRACE_GC16_FULL, DISPLAY_SCREEN);
            return display_home_clean(hl);
#endif
        }
    }
    EpdRect area = DISPLAY_SCREEN;
    if (!page) {
        // 书架翻页按16列对齐，底栏从1136开始，留在刷新区域外。/ Align shelf turns to 16 columns to keep the footer at 1136 out of the update.
        int mask = content_turn ? 15 : 31;
        int top = art.y & ~mask;
        int bottom = (art.y + art.height + mask) & ~mask;
        area = art = (EpdRect){0,top,684,bottom-top};
    }
    bool no_art=art.height<=0;
    if(no_art)art=(EpdRect){0,0,684,1216};
    use_scan_for(&E0470_WAVEFORM,MODE_GL16);
    if ((cover_count || midtone.width) && !s_bulk_io) epd_lcd_set_prefill_lines(64);
    epd_poweron();
    // 恢复底栏时只加重底栏序列，主体与封面按原有策略同步输出。
    // On reentry, strengthen only the footer while body and covers retain their existing profiles.
    const EpdWaveform* soft = display_natural_waveform();
    const EpdWaveform* art_wave = display_art_waveform();
    const bool only_midtone = !page && !shelf_entry && !departure && midtone.width > 0;
    const EpdWaveform* strong = no_art || only_midtone ? soft : art_wave;
    enum EpdDrawError err = EPD_DRAW_SUCCESS;
#ifdef IFINK_NAV_REGIONAL_CLEAN
    if (clean_body) {
#ifdef IFINK_NAV_PERIODIC_SETTLE
        // Stay within the 32-pixel GL16 alignment and clear neither status nor footer.
        EpdRect body = {0, 64, area.width, (navigation.y & ~31) - 64};
        TRACE_PLAN(TRACE_PERIODIC, TRACE_GL16_BODY, body);
        err = e0470_update_navigation_regions(hl, area, body, navigation, soft, art_wave, art_wave, false);
#else
        // 64 是状态栏 56 之下的首个 16 像素边界。/ 64 is the first 16-pixel boundary after the 56-pixel status bar.
        EpdRect body = {0, 64, area.width, navigation.y - 64};
        TRACE_PLAN(TRACE_PERIODIC, TRACE_GC16_BODY, body);
        err = e0470_update_navigation_body_clean(hl, area, body, navigation, soft, art_wave);
#endif
        if (err == EPD_DRAW_NO_PHASES_AVAILABLE || err == EPD_DRAW_INVALID_CROP) {
            TRACE_PLAN(err == EPD_DRAW_INVALID_CROP ? TRACE_INVALID_CROP : TRACE_NO_PHASES,
                       TRACE_GL16_DIFF, area);
            clean_body = false; // No scan started; keep the cleanup due for a later safe transition.
        }
    }
#endif
    if (!clean_body) {
        TRACE_PLAN(departure ? TRACE_DEPARTURE : (cover_count || midtone.width) ? TRACE_COVER : TRACE_NORMAL,
                   departure ? TRACE_GC16_DEPARTURE : (cover_count || midtone.width) ? TRACE_GC16_COVER : TRACE_GL16_DIFF, area);
        if (clean_navigation) TRACE_PLAN(TRACE_FOOTER, TRACE_GC16_FOOTER, navigation);
        if (midtone.width > 0)
            err = e0470_update_midtone_cover(hl,area,art,navigation,soft,strong,art_wave,
                                           clean_navigation,covers,cover_count,departure,midtone);
        else if (departure)
            err = e0470_update_content_departure(hl,area,art,navigation,soft,strong,art_wave,clean_navigation,covers,cover_count);
        else if (cover_count || !page)
            err = e0470_update_cover_regions(hl,area,art,navigation,soft,strong,art_wave,clean_navigation,covers,cover_count);
        else
            err = e0470_update_navigation_regions(hl,area,art,navigation,soft,strong,art_wave,clean_navigation);
    }
#ifdef IFINK_NAV_HEATMAP_WHITE
    if (err != EPD_DRAW_SUCCESS) e0470_discard_home_heatmap();
#endif
    if(err==EPD_DRAW_NO_PHASES_AVAILABLE || ((shelf_entry || departure || midtone.width) && err==EPD_DRAW_INVALID_CROP)){
        bool fallback_full = clean_navigation && !shelf_entry && !departure;
        TRACE_PLAN(err == EPD_DRAW_INVALID_CROP ? TRACE_INVALID_CROP : TRACE_NO_PHASES,
                   fallback_full ? TRACE_GC16_FULL : page ? TRACE_GL16_ALL : TRACE_GL16_DIFF, area);
        epd_hl_waveform(hl,fallback_full?&E0470_FULL_WAVEFORM:&E0470_WAVEFORM);
        err = page ? epd_hl_update_screen_full(hl,fallback_full?MODE_GC16:MODE_GL16,25)
                   : epd_hl_update_area(hl,MODE_GL16,25,area);
    }else if(err!=EPD_DRAW_SUCCESS && !(err & EPD_DRAW_POWER_FAILED)){
        TRACE_PLAN(err & EPD_DRAW_EMPTY_LINE_QUEUE ? TRACE_UNDERRUN : TRACE_SCAN_FAILURE,
                   TRACE_GC16_FULL, DISPLAY_SCREEN);
        // 不把半途光学状态当作参考帧；失败统一重建完整目标。/ Never treat an interrupted optical state as the baseline; rebuild the complete target after failure.
        if(err & EPD_DRAW_EMPTY_LINE_QUEUE){
            s_pclk_mhz=DISPLAY_PCLK_SAFE_MHZ;read_pico_epd_set_pclk(DISPLAY_PCLK_SAFE_MHZ);
        }
        epd_hl_waveform(hl,&E0470_FULL_WAVEFORM);
        err=present_after_clear(hl);
        s_page_refreshes=0;
    }
    if (clean_body && err == EPD_DRAW_SUCCESS) s_page_refreshes = 0;
    if (page && err == EPD_DRAW_SUCCESS) {
        s_navigation_clean = false;
        s_old_content_count = 0;
    }
    if (err != EPD_DRAW_SUCCESS) s_resume_clean = true;
    if (clean_navigation) ESP_LOGI(TAG, "navigation reentry cleanup result=%d", err);
    epd_hl_waveform(hl,&E0470_WAVEFORM);rails_keepalive();return err;
}

enum EpdDrawError update_display_navigation_page(EpdiyHighlevelState* hl, EpdRect art, EpdRect navigation) {
    return display_navigation_page(hl,art,navigation,false,NULL,0,false,false,(EpdRect){0});
}

enum EpdDrawError update_display_root_page(EpdiyHighlevelState* hl, EpdRect art, EpdRect navigation) {
    return display_navigation_page(hl,art,navigation,false,NULL,0,false,true,(EpdRect){0});
}

enum EpdDrawError update_display_cover_frame(EpdiyHighlevelState* hl, EpdRect art, EpdRect navigation,
                                             EpdRect midtone, bool root_page) {
    return display_navigation_page(hl,art,navigation,false,NULL,0,false,root_page,midtone);
}

enum EpdDrawError update_display_shelf_entry(EpdiyHighlevelState* hl, EpdRect art, EpdRect navigation,
                                            const EpdRect* covers, unsigned cover_count,EpdRect midtone) {
    return display_navigation_page(hl,art,navigation,true,covers,cover_count,false,false,midtone);
}

enum EpdDrawError update_display_content_turn(EpdiyHighlevelState* hl, EpdRect area,
                                              const EpdRect* old_regions, unsigned count,EpdRect midtone) {
    return display_navigation_page(hl,area,(EpdRect){0},false,old_regions,count,true,false,midtone);
}

enum EpdDrawError update_display_natural_area(EpdiyHighlevelState *hl,EpdRect area){
    DISPLAY_GUARD;
    return update_display_area_diff_with(hl,display_natural_waveform(),MODE_GL16,area);
}
