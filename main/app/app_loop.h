/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 *
 * 事件循环入口。app_main 只负责把硬件句柄填进来。
 *
 * Event-loop entry. app_main only fills in the hardware handles.
 */

#pragma once

#include "app.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    EpdiyHighlevelState* hl;
    uint8_t* fb;
    sc7a20h_handle_t acc;
    cst836u_handle_t tp;
    bool sensor_ready;
    /// 开机停在哪一页。断电续跑自检时是自检页，平时是概览页。/ First page: self-test when resuming a power-cut run, otherwise overview.
    const app_desc_t* first_app;
    /// 深睡时直接打开上次的阅读位置。/ Deep-sleep resume opens the previous reading position.
    bool reader_resume;
    /// 唤醒提示实际呈现的时刻（微秒）。/ Time when the wake notice was presented, in microseconds.
    int64_t wake_notice_shown_us;
    /// 在线升级启动页完成显示的时刻（微秒，0 表示未显示）。/ Time the online-update splash became visible, in microseconds (0 if skipped).
    int64_t upgrade_splash_shown_us;
} app_loop_config_t;

/// 不返回。/ Does not return.
void app_loop_run(const app_loop_config_t* config);

#ifdef __cplusplus
}
#endif
