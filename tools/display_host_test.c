/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 *
 * 真实 display.c 欠载恢复回归；仅模拟硬件与高层 framebuffer 边界。
 * Regression for real display.c underrun recovery, mocking hardware and high-level framebuffer boundaries only.
 * 冻结：目标画面不得丢失；白色基准只作用于后缓冲。
 * Frozen: Preserve the requested picture; the white baseline affects only the back buffer.
 */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "display.h"
#include "app_config.h"
#include "e0470_epaper_waveform.h"

#define FB_BYTES 128
const EpdWaveform E0470_WAVEFORM = {0}, E0470_FOLLOW_WAVEFORM = {1}, E0470_GRAY8_WAVEFORM = {2}, E0470_FULL_WAVEFORM = {3};
static uint8_t target[FB_BYTES], presented[FB_BYTES];
static int clocks, powerons, clears, draws, full_draws, safe_clock, prefill, last_mode, last_scan;
static bool white_baseline, correct_target_at_draw;
static const EpdWaveform *waveform_at_draw;
static enum EpdDrawError water_result;
static int water_calls;
static int release_calls,release_failures,poweroffs;
static int rail_off_failures;
static bool rails_remaining;
bool read_pico_rails_on(void) { return rails_remaining; }
int epd_width(void) { return 16; }
int epd_height(void) { return FB_BYTES / 8; }
#ifdef IFINK_NAV_SKIP_UNCHANGED
static enum EpdDrawError from_white_result;
#endif

enum EpdDrawError e0470_page_turn(EpdiyHighlevelState* hl, EpdRect area, e0470_turn_dir_t dir) {
    assert(hl && area.width > 0);
    ++water_calls;
    if (dir == E0470_TURN_RTL) assert(last_scan == READ_PICO_EPD_SCAN_FAST && prefill == 64);
    else assert(dir == E0470_TURN_TTB && last_scan == READ_PICO_EPD_SCAN_FULL && prefill == 127);
    return water_result;
}

const EpdWaveform *display_text_waveform(void){return &E0470_WAVEFORM;}
const EpdWaveform *display_natural_waveform(void){return &E0470_WAVEFORM;}
const EpdWaveform *display_art_waveform(void){return &E0470_WAVEFORM;}
enum EpdDrawError e0470_page_turn_with_waveform(EpdiyHighlevelState *hl,EpdRect area,e0470_turn_dir_t dir,const EpdWaveform *wave){assert(wave==display_text_waveform());return e0470_page_turn(hl,area,dir);}
static enum EpdDrawError region_result;
static int region_calls;
#ifdef IFINK_NAV_PERIODIC_SETTLE
static int periodic_calls;
#endif
static int navigation_clean_calls;
#ifdef IFINK_NAV_REGIONAL_CLEAN
static int body_clean_calls;
static enum EpdDrawError body_clean_result;
enum EpdDrawError e0470_update_navigation_body_clean(EpdiyHighlevelState *hl, EpdRect area,
    EpdRect body, EpdRect nav, const EpdWaveform *soft, const EpdWaveform *nav_wave) {
    assert(hl && area.y == 0 && area.width == 684 && area.height == 1216);
    assert(body.x == 0 && body.y == 64 && body.width == 684 && body.y + body.height == nav.y);
    assert(nav.y == 1136 && nav.height == 80 && soft == display_natural_waveform() && nav_wave == display_art_waveform());
    ++body_clean_calls;
    return body_clean_result;
}
#endif
static bool last_navigation_cleanup;
static unsigned cover_calls, departure_calls;
enum EpdDrawError e0470_update_regions(EpdiyHighlevelState *hl,EpdRect area,EpdRect art,const EpdWaveform *soft,const EpdWaveform *strong,enum EpdDrawMode mode){
    assert(hl&&area.x==0&&area.y==0&&area.width==684&&area.height==1216);
    assert(art.width==684&&soft&&strong&&mode==MODE_GL16);++region_calls;return region_result;
}

enum EpdDrawError e0470_update_navigation_regions(EpdiyHighlevelState *hl,EpdRect area,EpdRect art,EpdRect nav,const EpdWaveform *soft,const EpdWaveform *strong,const EpdWaveform *nav_wave,bool clean_navigation){
    assert(nav_wave==display_art_waveform());
    assert(nav.x==0&&nav.y==1136&&nav.width==684&&nav.height==80);
    last_navigation_cleanup = clean_navigation;
#ifdef IFINK_NAV_PERIODIC_SETTLE
    if (art.y == 64) {
        assert(art.height == 1056 && !clean_navigation && art.y + art.height < nav.y);
        ++periodic_calls;
    }
#endif
    return e0470_update_regions(hl,area,art,soft,strong,MODE_GL16);
}
enum EpdDrawError e0470_update_navigation_clean(EpdiyHighlevelState *hl,EpdRect area,EpdRect nav){
    assert(hl&&area.x==0&&area.y==0&&area.width==684&&area.height==1216);
    assert(nav.x==0&&nav.y==1136&&nav.width==684&&nav.height==80);
    ++navigation_clean_calls;
    if(region_result==EPD_DRAW_SUCCESS)memcpy(hl->back_fb,hl->front_fb,FB_BYTES);
    return region_result;
}
enum EpdDrawError e0470_update_cover_regions(EpdiyHighlevelState* hl,EpdRect area,EpdRect art,
    EpdRect nav,const EpdWaveform* soft,const EpdWaveform* strong,const EpdWaveform* nav_wave,
    bool clean_navigation,const EpdRect* covers,unsigned count) {
    assert(count==1 && covers[0].x==27 && covers[0].y==151 && covers[0].width==130 && covers[0].height==217);
    ++cover_calls;
    if (nav.height)
        return e0470_update_navigation_regions(hl,area,art,nav,soft,strong,nav_wave,clean_navigation);
    assert(!clean_navigation && area.x==0 && area.y==128 && area.width==684 && area.height==256);
    assert(art.y==area.y && art.height==area.height);
    return region_result;
}
enum EpdDrawError e0470_update_content_departure(EpdiyHighlevelState* hl,EpdRect area,EpdRect art,
    EpdRect nav,const EpdWaveform* soft,const EpdWaveform* strong,const EpdWaveform* nav_wave,
    bool clean_navigation,const EpdRect* regions,unsigned count) {
    ++departure_calls;
    if (nav.height) {
        assert(count==2 && regions[0].x==36 && regions[0].y==60 && regions[1].y==151);
        return e0470_update_navigation_regions(hl,area,art,nav,soft,strong,nav_wave,clean_navigation);
    }
    assert(count==1 && regions[0].y==151 && !clean_navigation);
    assert(area.x==0 && area.y==144 && area.width==684 && area.y+area.height==1136);
    assert(art.y==area.y && art.height==area.height);
    return region_result;
}

static int midtone_calls;
enum EpdDrawError e0470_update_midtone_cover(EpdiyHighlevelState* hl,EpdRect area,EpdRect art,
    EpdRect nav,const EpdWaveform* soft,const EpdWaveform* strong,const EpdWaveform* nav_wave,
    bool clean_navigation,const EpdRect* covers,unsigned count,bool departure,EpdRect midtone) {
    (void)art;(void)soft;(void)strong;(void)nav_wave;(void)clean_navigation;
    assert(area.width==684&&nav.y==1136&&!covers&&!count&&!departure);
    assert(midtone.x==41&&midtone.y==792&&midtone.width==161&&midtone.height==236);
    ++midtone_calls;
    memcpy(hl->back_fb,hl->front_fb,FB_BYTES);
    return EPD_DRAW_SUCCESS;
}

void read_pico_epd_set_pclk(int mhz) { ++clocks; safe_clock = mhz; }
void read_pico_epd_use_scan(read_pico_epd_scan_t scan) { last_scan = scan; }
void epd_lcd_set_prefill_lines(int lines) { prefill = lines; }
void epd_poweron(void) { ++powerons; }
void epd_poweroff(void) {
    ++poweroffs;
    rails_remaining = rail_off_failures > 0;
    if (rail_off_failures) --rail_off_failures;
}
bool read_pico_epd_release_drive(void){++release_calls;if(release_failures){--release_failures;return false;}return true;}
static bool fail_clear;
bool epd_clear(void) { assert(powerons > 0); ++clears; return !fail_clear; }
int64_t esp_timer_get_time(void) { return 1000000; }
// 与 highlevel.c:307 相同：该 API 清前缓冲，而不是参考后缓冲。
// Match highlevel.c:307: this API clears the front buffer, not the reference back buffer.
void epd_hl_set_all_white(EpdiyHighlevelState* hl) { memset(hl->front_fb, 255, FB_BYTES); }
void epd_hl_waveform(EpdiyHighlevelState* hl, const EpdWaveform* waveform) { hl->waveform = waveform; }
static enum EpdDrawError draw(EpdiyHighlevelState* hl, enum EpdDrawMode mode, int temperature, bool full) {
    assert((mode == MODE_DU || mode == MODE_GL16 || mode == MODE_GC16) && temperature == 25);
    ++draws;
    full_draws += full;
    last_mode = mode;
    waveform_at_draw = hl->waveform;
    white_baseline = true;
    for (size_t i = 0; i < FB_BYTES; ++i) if (hl->back_fb[i] != 255) white_baseline = false;
    correct_target_at_draw = memcmp(hl->front_fb, target, FB_BYTES) == 0;
    memcpy(presented, hl->front_fb, FB_BYTES);
    memcpy(hl->back_fb, hl->front_fb, FB_BYTES);
    return EPD_DRAW_SUCCESS;
}
enum EpdDrawError epd_hl_update_screen(EpdiyHighlevelState* hl, enum EpdDrawMode mode, int temperature) {
    return draw(hl, mode, temperature, false);
}
enum EpdDrawError epd_hl_update_screen_full(EpdiyHighlevelState* hl, enum EpdDrawMode mode, int temperature) {
    return draw(hl, mode, temperature, true);
}
enum EpdDrawError epd_hl_update_area(EpdiyHighlevelState* hl, enum EpdDrawMode mode, int temperature, EpdRect area) {
    (void)area;
    return draw(hl, mode, temperature, false);
}
enum EpdDrawError epd_hl_update_area_full(EpdiyHighlevelState* hl, enum EpdDrawMode mode, int temperature, EpdRect area) {
    (void)area;
    return draw(hl, mode, temperature, true);
}
enum EpdDrawError epd_hl_update_area_exact(EpdiyHighlevelState *hl,enum EpdDrawMode mode,int temp,EpdRect area,bool full){
    (void)area;
    return draw(hl,mode,temp,full);
}
// 与 highlevel.c:142 相同：白后缓冲后，强制整屏推目标前缓冲。
// Match highlevel.c:142: whiten the back buffer, then force a full update from the target front buffer.
enum EpdDrawError epd_hl_update_screen_from_white(EpdiyHighlevelState* hl, enum EpdDrawMode mode, int temperature) {
    memset(hl->back_fb, 255, FB_BYTES);
#ifdef IFINK_NAV_SKIP_UNCHANGED
    if (from_white_result != EPD_DRAW_SUCCESS) return from_white_result;
#endif
    return epd_hl_update_screen_full(hl, mode, temperature);
}

#ifdef IFINK_NAV_SKIP_UNCHANGED
static void test_unchanged_navigation(void) {
    uint8_t front[FB_BYTES], back[FB_BYTES];
    memset(front, 0x77, sizeof(front));
    memcpy(back, front, sizeof(back));
    EpdiyHighlevelState hl = {.front_fb=front, .back_fb=back, .waveform=&E0470_WAVEFORM};
    const EpdRect footer = {0,1136,684,80}, art = {0,128,684,928};
    const EpdRect cover = {27,151,130,217};
    for (int i=0; i<APP_UI_FAST_GC16_EVERY*3; ++i)
        assert(update_display_root_page(&hl,art,footer)==EPD_DRAW_SUCCESS);
    assert(!region_calls && !body_clean_calls && !powerons && !draws && !clears);

    front[FB_BYTES-1] ^= 0x01;
    for (int i=1; i<APP_UI_FAST_GC16_EVERY; ++i)
        assert(update_display_root_page(&hl,art,footer)==EPD_DRAW_SUCCESS);
    assert(region_calls==APP_UI_FAST_GC16_EVERY-1 && !body_clean_calls);

    memcpy(back,front,sizeof(back));
    for (int i=0; i<APP_UI_FAST_GC16_EVERY*3; ++i)
        assert(update_display_navigation_page(&hl,art,footer)==EPD_DRAW_SUCCESS);
    assert(region_calls==APP_UI_FAST_GC16_EVERY-1 && !navigation_clean_calls);
    front[FB_BYTES-1] ^= 0x01;
    assert(update_display_root_page(&hl,art,footer)==EPD_DRAW_SUCCESS);
#ifdef IFINK_NAV_PERIODIC_SETTLE
    assert(periodic_calls==1 && !body_clean_calls && !navigation_clean_calls && !draws && !clears);
    for (int i=0; i<APP_UI_FAST_GC16_EVERY; ++i)
        assert(update_display_navigation_page(&hl,art,footer)==EPD_DRAW_SUCCESS);
    assert(periodic_calls==2 && !body_clean_calls && !navigation_clean_calls && !draws && !clears);
#else
    assert(body_clean_calls==1 && !draws && !clears);
#endif

    memcpy(back,front,sizeof(back));
    display_navigation_clean_next();
    assert(update_display_root_page(&hl,art,footer)==EPD_DRAW_SUCCESS && last_navigation_cleanup);
    const EpdRect departing[] = {{36,60,304,64},cover};
    display_content_cleanup_next(departing,2);
    assert(update_display_root_page(&hl,art,footer)==EPD_DRAW_SUCCESS && departure_calls==1);
    assert(update_display_shelf_entry(&hl,art,footer,&cover,1,(EpdRect){0})==EPD_DRAW_SUCCESS && cover_calls==1);
    display_resume_clean_next();
    assert(update_display_root_page(&hl,art,footer)==EPD_DRAW_SUCCESS && clears==1 && draws==1);
    assert(update_display_home_clean(&hl,true)==EPD_DRAW_SUCCESS && navigation_clean_calls==1);

    region_result=EPD_DRAW_OTHER_ERROR;
    from_white_result=EPD_DRAW_OTHER_ERROR;
    memset(front,0xff,sizeof(front));
    assert(update_display_root_page(&hl,art,footer)==EPD_DRAW_OTHER_ERROR);
    assert(display_resume_clean_pending() && !memcmp(front,back,sizeof(back)));
    region_result=from_white_result=EPD_DRAW_SUCCESS;
    assert(update_display_root_page(&hl,art,footer)==EPD_DRAW_SUCCESS);
    assert(!display_resume_clean_pending() && clears==3 && draws==2);
    memset(front,0x22,sizeof(front));
    memset(back,0x44,sizeof(back));
    region_result=EPD_DRAW_POWER_FAILED;
    assert(update_display_root_page(&hl,art,footer)==EPD_DRAW_POWER_FAILED);
    assert(display_resume_clean_pending() && clears==3 && draws==2 && back[0]==0x44);
    fail_clear=true;
    assert(update_display_root_page(&hl,art,footer)==EPD_DRAW_POWER_FAILED);
    assert(display_resume_clean_pending() && clears==4 && draws==2 && back[0]==0x44);
    fail_clear=false;region_result=EPD_DRAW_SUCCESS;
    assert(update_display_root_page(&hl,art,footer)==EPD_DRAW_SUCCESS);
    assert(!display_resume_clean_pending() && clears==5 && draws==3 && !memcmp(front,back,sizeof(back)));

    const EpdRect turn = {0, 0, 16, 16};
    for (int landscape = 0; landscape <= 1; ++landscape) {
        water_result = from_white_result = EPD_DRAW_OTHER_ERROR;
        memset(front, 0x88 - landscape, sizeof(front));
        int prior_water = water_calls;
        enum EpdDrawError result = update_display_water_turn(
            &hl, turn, landscape ? E0470_TURN_TTB : E0470_TURN_RTL, landscape);
        assert(result == EPD_DRAW_OTHER_ERROR && water_calls == prior_water + 1);
        guard_draw_result(&hl, result);
        assert(display_resume_clean_pending());
        assert(update_display_root_page(&hl,art,footer) == EPD_DRAW_OTHER_ERROR);
        assert(display_resume_clean_pending());
        from_white_result = EPD_DRAW_SUCCESS;
        assert(update_display_root_page(&hl,art,footer) == EPD_DRAW_SUCCESS);
        assert(!display_resume_clean_pending() && !memcmp(front,back,sizeof(back)));
    }
    puts("display noop: zero scans and counts; one-nibble changes, footer, covers, wake, explicit clean and failure recovery passed");
}
#endif

static void test_status_strip_diff(void) {
    uint8_t front[FB_BYTES], back[FB_BYTES];
    memset(back, 0xff, sizeof(back));
    back[0] = 0xf0;
    memcpy(front, back, sizeof(front));
    const EpdiyHighlevelState hl = {.front_fb=front, .back_fb=back};
    const EpdRect horizontal = {0,0,16,4};
    const EpdRect rotated = {0,0,4,16};
    assert(!display_area_changed(&hl,horizontal) && !display_area_changed(&hl,rotated));

    // 只要有旧笔画需要擦除就应刷新，包括右边界上的最后一个像素。
    // An erased old stroke must count, including changes on the last pixel of the strip.
    front[0] = 0xff;
    assert(display_area_changed(&hl,horizontal) && display_area_changed(&hl,rotated));
    front[0] = back[0];
    front[3*8+7] = 0x0f;
    assert(display_area_changed(&hl,horizontal) && !display_area_changed(&hl,rotated));
    front[3*8+7] = back[3*8+7];
    front[15*8+1] = 0x0f;
    assert(!display_area_changed(&hl,horizontal) && display_area_changed(&hl,rotated));
    front[15*8+1] = back[15*8+1];
    front[15*8+7] = 0x0f;
    assert(!display_area_changed(&hl,horizontal) && !display_area_changed(&hl,rotated));
}

#ifndef IFINK_NAV_SKIP_UNCHANGED
static void test_cover_transition(void) {
    uint8_t front[FB_BYTES], back[FB_BYTES];
    memset(front,0x88,sizeof(front));
    memset(back,0xff,sizeof(back));
    EpdiyHighlevelState hl={.front_fb=front,.back_fb=back};
    const int before_clears=clears,before_draws=draws;
    const EpdRect cover={41,792,161,236};
    assert(update_display_cover_frame(&hl,(EpdRect){0,32,684,1088},(EpdRect){0,1136,684,80},
                                      cover,true)==EPD_DRAW_SUCCESS);
    assert(midtone_calls==1&&clears==before_clears&&draws==before_draws&&!memcmp(front,back,sizeof(back)));
}
#endif

int main(void) {
    test_status_strip_diff();
#ifdef IFINK_NAV_SKIP_UNCHANGED
    test_unchanged_navigation();
    return 0;
#endif
    // OTA使用同一个递归输出锁；嵌套的显示策略调用不能破坏配对。/ OTA shares the recursive output lock; nested display-policy calls keep ownership balanced.
    display_flash_begin();display_flash_begin();display_set_bulk_io(false);display_flash_end();display_flash_end();
    uint8_t front[FB_BYTES], back[FB_BYTES];
    for (size_t i = 0; i < FB_BYTES; ++i) target[i] = (uint8_t)(i * 37U + 3U);
    memcpy(front, target, FB_BYTES);
    memset(back, 0x55, FB_BYTES);
    EpdiyHighlevelState hl = {.front_fb = front, .back_fb = back, .waveform = &E0470_WAVEFORM};
    // 局部控件刷新不推进整页清残影计数；第 40 次整页差分才升级为 GC16。
    // Local control updates do not advance cleanup; only the 40th whole-page differential promotes to GC16.
    clears = draws = full_draws = last_mode = 0;
    for (int i = 0; i < 80; ++i)
        assert(update_display_area_with(&hl, &E0470_WAVEFORM, MODE_GL16, (EpdRect){0, 0, 16, 16}) == EPD_DRAW_SUCCESS);
    assert(last_mode == MODE_GL16);
    // 反复局部差分不强驱动未变像素，也不累积整页 GC16 计数。
    // Repeated local differentials neither force unchanged pixels nor advance whole-page GC16 cleanup.
    int locals_full = full_draws;
    for (int i = 0; i < 200; ++i)
        assert(update_display_area_diff_with(&hl, &E0470_WAVEFORM, MODE_GL16,
                                            (EpdRect){0, 160, 684, 936}) == EPD_DRAW_SUCCESS);
    assert(full_draws == locals_full && last_mode == MODE_GL16);
    for (int i = 0; i < APP_UI_GC16_EVERY - 1; ++i) {
        assert(update_display_mode_diff(&hl, MODE_GL16) == EPD_DRAW_SUCCESS);
        assert(last_mode == MODE_GL16);
    }
    assert(update_display_mode_diff(&hl, MODE_GL16) == EPD_DRAW_SUCCESS);
    assert(last_mode == MODE_GC16);

    // 普通系统页用完整灰阶表，每三次整理一遍全像素，达到阈值时才 GC16。
    // Ordinary pages use the full gray ladder, settle every third page, and run GC16 only at the threshold.
    for (int i = 0; i < APP_UI_FAST_GC16_EVERY - 1; ++i) {
        int prior_full = full_draws;
        assert(update_display_fast_page(&hl) == EPD_DRAW_SUCCESS);
        assert(last_mode == MODE_GL16 && last_scan == READ_PICO_EPD_SCAN_FULL);
        assert(waveform_at_draw == &E0470_WAVEFORM);
        assert(full_draws - prior_full == ((i + 1) % APP_UI_FAST_GL16_SETTLE_EVERY == 0));
    }
    assert(update_display_fast_page(&hl) == EPD_DRAW_SUCCESS);
    assert(last_mode == MODE_GC16 && last_scan == READ_PICO_EPD_SCAN_FULL && full_draws > 0);

    // Image pages clear the optical state and use the full grayscale waveform.
    memcpy(front, target, FB_BYTES);
    memset(back, 0x55, FB_BYTES);
    clears = draws = 0;
    assert(update_display_image_gray(&hl) == EPD_DRAW_SUCCESS);
    assert(clears == 1 && draws == 1 && white_baseline && correct_target_at_draw);
    assert(last_mode == MODE_GC16 && waveform_at_draw == &E0470_FULL_WAVEFORM &&
           hl.waveform == &E0470_WAVEFORM);

    // 首页与周期清理复用底栏路径，单轮输出且不擦白。/ Home and periodic cleanup share the footer path, without a serial pass or white preclear.
    memcpy(front,target,FB_BYTES);memset(back,0x55,FB_BYTES);
    clears=draws=full_draws=0;
    assert(update_display_home_clean(&hl,true)==EPD_DRAW_SUCCESS);
    assert(!clears&&!draws&&!full_draws&&navigation_clean_calls==1);
    assert(last_scan==READ_PICO_EPD_SCAN_FULL);
    assert(hl.waveform==&E0470_WAVEFORM&&!memcmp(front,target,FB_BYTES)&&!memcmp(back,target,FB_BYTES));

    clocks = powerons = clears = draws = full_draws = last_mode = 0;
    guard_draw_result(&hl, EPD_DRAW_SUCCESS);
    guard_draw_result(&hl, EPD_DRAW_OTHER_ERROR);
    assert(!clocks && !clears && !draws && !memcmp(front, target, FB_BYTES));
    for (int bulk = 0; bulk < 2; ++bulk) {
        memcpy(front, target, FB_BYTES);
        memset(back, 0x55, FB_BYTES);
        clocks = powerons = clears = draws = full_draws = last_mode = 0;
        display_set_bulk_io(bulk != 0);
        guard_draw_result(&hl, EPD_DRAW_EMPTY_LINE_QUEUE | EPD_DRAW_OTHER_ERROR);
        if (memcmp(front, target, FB_BYTES)) {
            fputs("FAIL: underrun recovery erased target front_fb (white screen regression)\n", stderr);
            return 1;
        }
        assert(correct_target_at_draw && !memcmp(presented, target, FB_BYTES));
        assert(white_baseline && full_draws == 1 && draws == 1);
        assert(!memcmp(back, target, FB_BYTES));
        assert(clocks == 1 && safe_clock == DISPLAY_PCLK_SAFE_MHZ && display_pclk_mhz() == DISPLAY_PCLK_SAFE_MHZ);
        assert(powerons == 1 && clears == 1 && prefill == (bulk ? 127 : 32));
    }
    // 无变化/错误输出也释放驱动；失败重试有节流，成功后不再访问总线，不额外推屏。
    // Release after all output paths; throttle failure retries and stop on success without extra scans.
    int release_before=release_calls,draw_before=draws;
    release_failures=2;rails_keepalive();assert(release_calls==release_before+1);
    rails_idle_check(1049);assert(release_calls==release_before+1);
    rails_idle_check(1050);assert(release_calls==release_before+2);
    rails_idle_check(1099);assert(release_calls==release_before+2);
    rails_idle_check(1100);assert(release_calls==release_before+3);
    rails_idle_check(1150);assert(release_calls==release_before+3&&draws==draw_before);
    int prior_off=poweroffs;rails_idle_check(9000);assert(poweroffs==prior_off+1);
    prior_off=poweroffs;rail_off_failures=2;display_poweroff();
    assert(poweroffs==prior_off+3 && !read_pico_rails_on());
    prior_off=poweroffs;rail_off_failures=4;display_poweroff();
    assert(poweroffs==prior_off+3 && read_pico_rails_on());
    rails_idle_check(20000);assert(poweroffs==prior_off+3);
    rail_off_failures=0;display_poweroff();assert(!read_pico_rails_on());
    // 缺波形直接沿用 GL16；扫描中断则从白底重建整屏目标，不把半途像素当作已完成。
    // Missing phases use GL16; an interrupted scan rebuilds the target from white.
    display_set_bulk_io(false);
    memcpy(front, target, FB_BYTES);
    memset(back, 0x55, FB_BYTES);
    water_calls = draws = clears = 0;
    water_result = EPD_DRAW_NO_PHASES_AVAILABLE;
    const EpdRect turn = {0, 0, 16, 16};
    assert(update_display_water_turn(&hl, turn, E0470_TURN_RTL, false) == EPD_DRAW_SUCCESS);
    assert(water_calls == 1 && draws == 1 && !clears && last_mode == MODE_GL16);
    memset(back, 0x55, FB_BYTES);
    water_result = EPD_DRAW_OTHER_ERROR;
    assert(update_display_water_turn(&hl, turn, E0470_TURN_RTL, false) == EPD_DRAW_SUCCESS);
    assert(water_calls == 2 && clears == 1 && white_baseline && correct_target_at_draw);
    assert(last_mode == MODE_GC16 && !memcmp(back, target, FB_BYTES));

    water_calls = draws = full_draws = clears = 0;
    water_result = EPD_DRAW_NO_PHASES_AVAILABLE;
    assert(update_display_water_turn(&hl, turn, E0470_TURN_TTB, true) == EPD_DRAW_SUCCESS);
    assert(water_calls == 1 && draws == 1 && !full_draws && !clears && last_mode == MODE_GL16);
    water_result = EPD_DRAW_SUCCESS;
    assert(update_display_water_turn(&hl, turn, E0470_TURN_TTB, true) == EPD_DRAW_SUCCESS);
    assert(water_calls == 2 && draws == 1 && !clears);
    water_result = EPD_DRAW_EMPTY_LINE_QUEUE;
    assert(update_display_water_turn(&hl, turn, E0470_TURN_TTB, true) == EPD_DRAW_SUCCESS);
    assert(water_calls == 3 && clears == 1 && white_baseline && correct_target_at_draw);
    for (unsigned i = 0; i < 8; ++i)
        assert(update_display_water_turn(&hl, turn, E0470_TURN_TTB, true) == EPD_DRAW_SUCCESS);
    assert(water_calls == 3 && clears == 1 && draws == 10 && full_draws == 1 && last_mode == MODE_GL16);
    water_result = EPD_DRAW_SUCCESS;
    assert(update_display_water_turn(&hl, turn, E0470_TURN_RTL, false) == EPD_DRAW_SUCCESS);
    assert(water_calls == 4 && clears == 1);

    draws = full_draws = clears = 0;
    memset(back, 0x55, FB_BYTES);
    assert(update_display_with(&hl, &E0470_FULL_WAVEFORM, MODE_GC16) == EPD_DRAW_SUCCESS);
    assert(draws == 1 && !full_draws && !clears && !white_baseline);
    assert(waveform_at_draw == &E0470_FULL_WAVEFORM && correct_target_at_draw);
    assert(update_display_full(&hl) == EPD_DRAW_SUCCESS);
    assert(draws == 2 && full_draws == 1 && !clears && last_mode == MODE_GC16);
    // 全区域包含导航；缺资源回退灰阶，中途失败重建完整目标。/ Include navigation; missing resources fall back and interrupted scans recover the target.
    for(int failure=0;failure<3;++failure){
        update_display_full(&hl);region_calls=0;clears=draws=0;
        region_result=failure==0?EPD_DRAW_SUCCESS:failure==1?EPD_DRAW_NO_PHASES_AVAILABLE:EPD_DRAW_OTHER_ERROR;
        assert(update_display_natural_page(&hl,(EpdRect){0,128,684,928})==EPD_DRAW_SUCCESS);
        assert(region_calls==1);assert(draws==(failure!=0));assert(clears==(failure==2));
    }
    // 底栏分区无第二轮输出；分配失败回退、欠载先降频后重建，周期清理不新增。/ No serial footer pass; allocation fallback and underrun recovery retain the existing cleanup cadence.
    for(int failure=0;failure<4;++failure){
        update_display_full(&hl);region_calls=0;clears=draws=0;
        int before_clock=clocks;
        region_result=failure==0?EPD_DRAW_SUCCESS:failure==1?EPD_DRAW_NO_PHASES_AVAILABLE:failure==2?EPD_DRAW_OTHER_ERROR:EPD_DRAW_EMPTY_LINE_QUEUE;
        assert(update_display_navigation_page(&hl,(EpdRect){0},(EpdRect){0,1136,684,80})==EPD_DRAW_SUCCESS);
        assert(region_calls==1&&draws==(failure!=0)&&clears==(failure>=2));
        assert(clocks==before_clock+(failure==3));
        assert(hl.waveform==&E0470_WAVEFORM);
    }
    update_display_full(&hl);region_calls=navigation_clean_calls=0;draws=clears=0;region_result=EPD_DRAW_SUCCESS;
    const EpdRect footer = {0,1136,684,80};
    display_navigation_clean_next();
    assert(update_display_navigation_page(&hl,(EpdRect){0},footer)==EPD_DRAW_SUCCESS);
    assert(last_navigation_cleanup && region_calls==1 && !draws && !clears);
    assert(update_display_navigation_page(&hl,(EpdRect){0},footer)==EPD_DRAW_SUCCESS);
    assert(!last_navigation_cleanup && region_calls==2);
    display_navigation_clean_next();
    region_result=EPD_DRAW_NO_PHASES_AVAILABLE;
    assert(update_display_navigation_page(&hl,(EpdRect){0},footer)==EPD_DRAW_SUCCESS);
    assert(last_navigation_cleanup && draws==1 && last_mode==MODE_GC16 &&
           waveform_at_draw==&E0470_FULL_WAVEFORM && !clears);
    region_result=EPD_DRAW_SUCCESS;
    assert(update_display_navigation_page(&hl,(EpdRect){0},footer)==EPD_DRAW_SUCCESS);
    assert(!last_navigation_cleanup);

    update_display_full(&hl);region_calls=navigation_clean_calls=0;draws=clears=0;
    for(int i=0;i<APP_UI_FAST_GC16_EVERY;++i)
        assert(update_display_navigation_page(&hl,(EpdRect){0,128,684,928},(EpdRect){0,1136,684,80})==EPD_DRAW_SUCCESS);
    assert(region_calls==APP_UI_FAST_GC16_EVERY-1&&navigation_clean_calls==1&&!draws&&!clears);
    update_display_full(&hl);region_calls=navigation_clean_calls=0;draws=clears=0;
    const EpdRect cover = {27,151,130,217}, art = {0,128,684,928};
    for(int i=0;i<=APP_UI_FAST_GC16_EVERY;++i)
        assert(update_display_shelf_entry(&hl,art,footer,&cover,1,(EpdRect){0})==EPD_DRAW_SUCCESS);
    assert(cover_calls==APP_UI_FAST_GC16_EVERY+1&&!navigation_clean_calls&&!draws&&!clears);
    assert(update_display_shelf_entry(&hl,(EpdRect){20,151,450,230},(EpdRect){0},&cover,1,(EpdRect){0})==EPD_DRAW_SUCCESS);
    assert(cover_calls==APP_UI_FAST_GC16_EVERY+2&&!navigation_clean_calls&&!draws&&!clears);
    display_navigation_clean_next();
    region_result=EPD_DRAW_NO_PHASES_AVAILABLE;
    assert(update_display_shelf_entry(&hl,art,footer,&cover,1,(EpdRect){0})==EPD_DRAW_SUCCESS);
    assert(last_navigation_cleanup && draws==1 && last_mode==MODE_GL16 && !clears);
    region_result=EPD_DRAW_SUCCESS;
    update_display_full(&hl);region_calls=navigation_clean_calls=0;draws=clears=0;
    for (int i=1;i<APP_UI_FAST_GC16_EVERY;++i)
        assert(update_display_navigation_page(&hl,art,footer)==EPD_DRAW_SUCCESS);
    const EpdRect departing[]={{36,60,304,64},cover};
    display_content_cleanup_next(departing,2);
    assert(update_display_navigation_page(&hl,(EpdRect){0},footer)==EPD_DRAW_SUCCESS);
    assert(departure_calls==1 && !draws && !clears && !navigation_clean_calls);
    assert(update_display_navigation_page(&hl,art,footer)==EPD_DRAW_SUCCESS);
    assert(departure_calls==1 && navigation_clean_calls==1);

    display_content_cleanup_next(departing,2);
    display_navigation_clean_next();
    region_result=EPD_DRAW_NO_PHASES_AVAILABLE;
    assert(update_display_navigation_page(&hl,(EpdRect){0},footer)==EPD_DRAW_SUCCESS);
    assert(departure_calls==2 && draws==1 && last_mode==MODE_GL16 && !clears);
    region_result=EPD_DRAW_SUCCESS;
    const EpdRect shelf_area={0,148,684,988};
    assert(update_display_content_turn(&hl,shelf_area,&cover,1,(EpdRect){0})==EPD_DRAW_SUCCESS);
    assert(departure_calls==3 && draws==1 && !clears);

#ifdef IFINK_NAV_REGIONAL_CLEAN
    for (int scenario = 0; scenario < 5; ++scenario) {
        update_display_full(&hl);
        region_calls = navigation_clean_calls = body_clean_calls = draws = clears = 0;
        body_clean_result = EPD_DRAW_SUCCESS;
        for (int i = 1; i < APP_UI_FAST_GC16_EVERY; ++i)
            assert(update_display_root_page(&hl, art, footer) == EPD_DRAW_SUCCESS);
        if (scenario == 1) display_navigation_clean_next();
        if (scenario == 2) body_clean_result = EPD_DRAW_NO_PHASES_AVAILABLE;
        if (scenario == 3) body_clean_result = EPD_DRAW_EMPTY_LINE_QUEUE;
        if (scenario == 4) display_content_cleanup_next(departing,2);
        assert(update_display_root_page(&hl, art, footer) == EPD_DRAW_SUCCESS);
        assert(!navigation_clean_calls);
        assert(body_clean_calls == (scenario == 0 || scenario == 2 || scenario == 3));
        assert(region_calls == APP_UI_FAST_GC16_EVERY - 1 + (scenario == 1 || scenario == 2 || scenario == 4));
        assert(clears == (scenario == 3) && draws == (scenario == 3));
        if (scenario == 1) assert(last_navigation_cleanup);
        body_clean_calls = 0;
        body_clean_result = EPD_DRAW_SUCCESS;
        assert(update_display_root_page(&hl, art, footer) == EPD_DRAW_SUCCESS);
        assert(body_clean_calls == (scenario == 1 || scenario == 2 || scenario == 4));
    }
#endif

    // 唤醒先完成一次清理，再恢复原有阅读出口；同一次唤醒不重复清理。
    // Clean once after wake, then restore the existing reader path without a second cleanup.
    for(int root=0;root<3;++root){
        memcpy(front,target,FB_BYTES);memset(back,0x88,FB_BYTES);draws=clears=0;
        display_resume_clean_next();assert(display_resume_clean_pending());
        if(root==0)assert(update_display_navigation_page(&hl,(EpdRect){0},(EpdRect){0,1136,684,80})==EPD_DRAW_SUCCESS);
        else if(root==1)assert(update_display_home_clean(&hl,true)==EPD_DRAW_SUCCESS);
        else assert(update_display_full(&hl)==EPD_DRAW_SUCCESS);
        assert(!display_resume_clean_pending()&&draws==1&&clears==1&&white_baseline&&correct_target_at_draw);
        assert(last_mode==MODE_GC16&&waveform_at_draw==&E0470_FULL_WAVEFORM&&last_scan==READ_PICO_EPD_SCAN_FULL);
        assert(!memcmp(front,target,FB_BYTES)&&!memcmp(back,target,FB_BYTES));
        assert(update_display_mode_diff(&hl,MODE_GL16)==EPD_DRAW_SUCCESS);
        assert(clears==1&&draws==2&&waveform_at_draw==&E0470_WAVEFORM);
    }
#ifndef IFINK_NAV_SKIP_UNCHANGED
    test_cover_transition();
#endif
    puts("display underrun: front retained, white back baseline, full GC16 recovery and bulk prefill passed");
}
