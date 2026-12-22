/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 *
 * 基于 MindReset Read Pico 官方 E0470 波形与刷新路径实现。
 * Built on the MindReset Read Pico E0470 waveform and refresh path.
 * 错相揭页引擎。应用只依赖本公开接口，不依赖条带或 LUT 的内部布局。
 * Staggered page-turn engine. Applications depend on this public API, not the internal band or LUT layout.
 */

#pragma once

#include <stdbool.h>
#include "epd_highlevel.h"
#include "epdiy.h"

#ifdef __cplusplus
extern "C" {
#endif

enum EpdDrawError e0470_update_midtone_cover(EpdiyHighlevelState* hl, EpdRect area, EpdRect art,
    EpdRect navigation, const EpdWaveform* soft, const EpdWaveform* strong,
    const EpdWaveform* nav, bool clean_navigation, const EpdRect* covers, unsigned count,
    bool departure, EpdRect midtone);

/// 逻辑屏幕上的揭页方向；库内按当前旋转映射到 framebuffer。/ Logical direction mapped through the current rotation.
typedef enum {
    E0470_TURN_LTR = 0,
    E0470_TURN_RTL = 1,
    E0470_TURN_TTB = 2,
    E0470_TURN_BTT = 3,
} e0470_turn_dir_t;

#define E0470_TURN_DEFAULT_TICK_US 21000

const char* e0470_turn_dir_name(e0470_turn_dir_t dir);

/// 每拍目标时长；默认 21ms × 52 ≈ 1.1s。/ Target tick duration; default 21ms × 52 ≈ 1.1s.
void e0470_page_turn_set_tick_us(int us);
int e0470_page_turn_tick_us(void);
/// 离开阅读时释放按需分配的相位表。/ Release the lazily allocated phase table when leaving the reader.
void e0470_page_turn_release(void);

/// `area` 是逻辑坐标；无可用 GL16 时返回 `EPD_DRAW_NO_PHASES_AVAILABLE`，不刷屏。
/// `area` uses logical coordinates; unavailable GL16 phases return without scanning.
/// 调用方负责 FAST 扫描与 HV 轨保活。/ Caller owns FAST scanning and HV rail keepalive.
enum EpdDrawError e0470_page_turn(
    EpdiyHighlevelState* hl, EpdRect area, e0470_turn_dir_t dir
);

/// 纯文字可选择独立柔化序列，保持现有16带与节拍。/ Select a text-specific sequence with the existing 16 bands and timing.
enum EpdDrawError e0470_page_turn_with_waveform(EpdiyHighlevelState *hl,EpdRect area,e0470_turn_dir_t dir,const EpdWaveform *waveform);
/// 同一扫描相位内同步输出柔和文字和校准插图，成功后才提交参考帧。/ Scan soft text and calibrated art in shared phases; commit the baseline only on success.
enum EpdDrawError e0470_update_regions(EpdiyHighlevelState *hl,EpdRect area,EpdRect art,const EpdWaveform *soft,const EpdWaveform *strong,enum EpdDrawMode mode);

/// 主体使用原有序列；底栏可在同轮用完整 GC16 清理，也可只驱动变化像素。
/// Keep the existing body profiles and clean all footer pixels or drive only changes in the same scan.
enum EpdDrawError e0470_update_navigation_regions(EpdiyHighlevelState *hl,EpdRect area,EpdRect art,EpdRect navigation,const EpdWaveform *soft,const EpdWaveform *strong,const EpdWaveform *nav,bool clean_navigation);
/// 同轮加强封面矩形内的深灰像素。/ Strengthen dark pixels inside cover rectangles in the same scan.
enum EpdDrawError e0470_update_cover_regions(EpdiyHighlevelState* hl, EpdRect area, EpdRect art,
    EpdRect navigation, const EpdWaveform* soft, const EpdWaveform* strong,
    const EpdWaveform* nav, bool clean_navigation, const EpdRect* covers, unsigned cover_count);
/// 旧内容矩形内原为非白色的像素使用完整波形定稿。/ Settle previously nonwhite pixels within old content rectangles.
enum EpdDrawError e0470_update_content_departure(EpdiyHighlevelState* hl, EpdRect area, EpdRect art,
    EpdRect navigation, const EpdWaveform* soft, const EpdWaveform* strong,
    const EpdWaveform* nav, bool clean_navigation, const EpdRect* old_regions, unsigned region_count);

#ifdef IFINK_NAV_HEATMAP_WHITE
void e0470_capture_home_heatmap(EpdiyHighlevelState *hl, EpdRect cell, int x_step, int y_step,
                                int columns, int rows);
void e0470_discard_home_heatmap(void);
#endif

/// 主体和底栏在同一轮完整清理。/ Clean both the body and footer in the same scan.
enum EpdDrawError e0470_update_navigation_clean(EpdiyHighlevelState *hl,EpdRect area,EpdRect navigation);
enum EpdDrawError e0470_update_navigation_body_clean(EpdiyHighlevelState *hl, EpdRect area,
    EpdRect body, EpdRect navigation, const EpdWaveform *soft, const EpdWaveform *nav);

#ifdef __cplusplus
}
#endif
