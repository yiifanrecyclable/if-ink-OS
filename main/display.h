/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 *
 * 墨水屏刷新、HV 轨空闲超时、pclk 回退。
 *
 * EPD present, HV-rail idle timeout, and pclk fallback.
 */

#pragma once

#include <stdint.h>
#include "display_io.h"

#include "epd_highlevel.h"
#include "epdiy.h"
#include "e0470_page_turn.h"
#include "read_pico_epd_timing.h"

#ifdef __cplusplus
extern "C" {
#endif

/// 唤醒后的首个完整目标须清除壁纸；成功后自动恢复常规刷新。/ Clean wallpaper on the first complete post-wake target; ordinary refresh resumes after success.
void display_resume_clean_next(void);
bool display_resume_clean_pending(void);
/// 底栏重新出现时清理其整个区域。/ Clean the complete navigation area when it next appears.
void display_navigation_clean_next(void);
#ifdef IFINK_NAV_HEATMAP_WHITE
void display_capture_home_heatmap(EpdiyHighlevelState *hl, EpdRect cell, int x_step, int y_step,
                                  int columns, int rows);
void display_discard_home_heatmap(void);
#endif

// LCD 像素时钟：只决定有效像素段占一行的多少，剩下的由行结束段补足——行周期被锁在
// 波形标定的帧周期上，所以调 pclk 不会让刷新变快，只影响 DMA 的供数余量。12MHz 是
// epdiy 的保守默认值，18MHz 实测稳定（前提是 PSRAM 跑在 120MHz，80MHz 下 16MHz
// 就喂不满 DMA），开机锁 18MHz 留足余量。
// LCD pixel clock: it only sets how much of the line the active pixels occupy;
// the line-end pad fills the rest. The line period is locked to the waveform
// frame time, so pclk does not make refresh faster — it only changes DMA slack.
// 12 MHz is epdiy's conservative default; 18 MHz is stable here when PSRAM runs
// at 120 MHz (at 80 MHz even 16 MHz starves DMA). Boot locks 18 MHz for margin.
#define DISPLAY_PCLK_DEFAULT_MHZ 18
// 出现供数不足（EPD_DRAW_EMPTY_LINE_QUEUE）时退回这个确定安全的频率。
// Fall back to this known-safe clock on underrun (EPD_DRAW_EMPTY_LINE_QUEUE).
#define DISPLAY_PCLK_SAFE_MHZ READ_PICO_EPD_PCLK_MIN_MHZ
// 工程页上还能继续往上试。行消隐与 CKV 宽度会跟着频率重解。
// The lab page can still step higher. Line blanking and CKV width re-solve with the clock.
#define DISPLAY_PCLK_MIN_MHZ READ_PICO_EPD_PCLK_MIN_MHZ
#define DISPLAY_PCLK_MAX_MHZ READ_PICO_EPD_PCLK_MAX_MHZ
#define DISPLAY_PCLK_STEP_MHZ 1

void rails_keepalive(void);
void rails_idle_check(int64_t now_ms);
/// 睡眠/关机前同步释放驱动并断电，不依赖后续主循环重试。/ Synchronously release drive and power off before sleep, without relying on future loop retries.
void display_poweroff(void);

/// 大量文件I/O期间增加扫描预填，调用方离开时恢复。/ Increase scan prefill during bulk file I/O; caller restores on exit.
void display_set_bulk_io(bool active);

enum EpdDrawError update_display_mode(EpdiyHighlevelState* hl, enum EpdDrawMode mode);
/// 普通页面切换使用真实差分 GL16；未变化像素不进入 dirty map。
/// True differential GL16 for ordinary page transitions; unchanged pixels stay clean.
enum EpdDrawError update_display_mode_diff(EpdiyHighlevelState* hl, enum EpdDrawMode mode);
/// 系统页切换：16 灰阶差分 GL16，间隔性全像素灰阶整理，累计若干次同步做 GC16；不安排延迟二次刷新。
/// System page transition: 16-gray differential GL16 with periodic full-pixel gray settling and synchronous GC16 cleanup.
enum EpdDrawError update_display_fast_page(EpdiyHighlevelState* hl);
enum EpdDrawError update_display_from_white(EpdiyHighlevelState* hl);
enum EpdDrawError update_display_from_white_with(
    EpdiyHighlevelState* hl, const EpdWaveform* waveform, enum EpdDrawMode mode
);
/// 把前缓冲铺白再 GC16 全刷，物理屏回到白底。
/// Paint the front buffer white and GC16 the panel back to white.
enum EpdDrawError update_display_white(EpdiyHighlevelState* hl);
enum EpdDrawError update_display_full(EpdiyHighlevelState* hl);
/// 图片页清除旧光学状态，再驱动完整灰阶。/ Clear the prior optical state and drive the full gray ladder for images.
enum EpdDrawError update_display_image_gray(EpdiyHighlevelState* hl);
/// 首页单轮完整清理，底栏复用各主页面的变化像素校准。/ Clean Home in one scan with the same changed-pixel footer calibration as other root pages.
enum EpdDrawError update_display_home_clean(EpdiyHighlevelState* hl, bool home_setting);
enum EpdDrawError update_display_with(
    EpdiyHighlevelState* hl, const EpdWaveform* waveform, enum EpdDrawMode mode
);
/// 灰阶图还在屏上时置位：菜单盖上来或离页先刷白，避免从中间灰差分。
/// Set while a gray image is still on panel: wipe to white before the menu or leave so the next update is not a mid-gray differential.
void display_hold_white_exit(bool hold);
bool display_take_white_exit(void);
/// 比较帧缓冲物理坐标下的区域，调用方保证边界有效。
/// Compare a valid area in physical framebuffer coordinates.
bool display_area_changed(const EpdiyHighlevelState* hl, EpdRect physical);
enum EpdDrawError update_display_reader_area(EpdiyHighlevelState* hl, const EpdWaveform* waveform,
                                             enum EpdDrawMode mode, EpdRect area, bool full);
enum EpdDrawError update_display_reader_status(EpdiyHighlevelState* hl,EpdRect strip);
enum EpdDrawError update_display_area_with(
    EpdiyHighlevelState* hl, const EpdWaveform* waveform, enum EpdDrawMode mode,
    EpdRect area
);
/// 动画定稿只驱动真实差异，不强制把区域内所有 GL16 像素重刷。
/// Animation settle drives real differences only instead of forcing every GL16 pixel in the area.
/// 在指定区域驱动全部像素，用于局部定稿和清残影。/ Drive all pixels within an area for local settling and ghost cleanup.
enum EpdDrawError update_display_area_full_with(
    EpdiyHighlevelState* hl, const EpdWaveform* waveform, enum EpdDrawMode mode,
    EpdRect area
);
enum EpdDrawError update_display_area_diff_with(
    EpdiyHighlevelState* hl, const EpdWaveform* waveform, enum EpdDrawMode mode,
    EpdRect area
);
/// 横屏错相使用普通扫描时序；中断后恢复基准并改用差分翻页，直至重启。
/// Landscape turns use normal scan timing; after an interruption, rebuild the baseline and use differential turns until reboot.
enum EpdDrawError update_display_water_turn(EpdiyHighlevelState* hl, EpdRect area,
                                             e0470_turn_dir_t dir, bool landscape);
/// 动画中间帧使用灰阶波形，但不累计周期清屏计数；动画最终帧走普通刷新出口。
/// Use grayscale for animation strips without advancing periodic cleanup; the final frame uses the normal path.

/// 当前像素时钟。/ Current pixel clock.
int display_pclk_mhz(void);
/// 出现供数不足就退回安全频率并整屏重刷，其它错误码原样忽略。
/// On underrun, drop to the safe clock and full-refresh; other error bits are ignored.
void guard_draw_result(EpdiyHighlevelState* hl, enum EpdDrawError result);

/// 同步自然分区刷新，覆盖完整导航；周期全刷保持。/ Synchronous natural regions include navigation and preserve periodic cleanup.
enum EpdDrawError update_display_natural_page(EpdiyHighlevelState *hl,EpdRect art);

/// 主体、封面与底栏同轮输出，必要时在同一轮完整清理底栏。
/// Present body, covers and navigation together, including requested footer cleanup in the same scan.
enum EpdDrawError update_display_navigation_page(EpdiyHighlevelState *hl,EpdRect art,EpdRect navigation);
enum EpdDrawError update_display_root_page(EpdiyHighlevelState *hl, EpdRect art, EpdRect navigation);
enum EpdDrawError update_display_cover_frame(EpdiyHighlevelState* hl, EpdRect art, EpdRect navigation,
                                             EpdRect midtone, bool root_page);
/// 首页进书架的单轮封面清理；底栏为空时只刷新补图所在的行。/ Clean covers on Home-to-shelf entry; without a footer, update only the batch row.
enum EpdDrawError update_display_shelf_entry(EpdiyHighlevelState* hl, EpdRect art, EpdRect navigation,
                                            const EpdRect* covers, unsigned cover_count,EpdRect midtone);
/// 旧封面与胶囊在目标页同轮局部清理。/ Clean departing covers and capsule in the target page's scan.
#define DISPLAY_CONTENT_REGION_MAX 4
void display_content_cleanup_next(const EpdRect* old_regions, unsigned count);
enum EpdDrawError update_display_content_turn(EpdiyHighlevelState* hl, EpdRect area,
                                             const EpdRect* old_regions, unsigned count,EpdRect midtone);

/// 列表滑动仅以柔和序列输出实际变化区域。/ Scrolling uses soft sequences for real differences only.
enum EpdDrawError update_display_natural_area(EpdiyHighlevelState *hl,EpdRect area);

#ifdef __cplusplus
}
#endif
