/* SPDX-License-Identifier: Apache-2.0 */
#pragma once

#include <stdint.h>

enum { UI_PREPARE_SPLASH_MIN_MS = 3500, UI_PREPARE_SPLASH_BUDGET_MS = 5000 };

/// 使用内建字体绘制启动准备页。/ Draw the startup preparation screen with the built-in face.
void ui_prepare_splash_draw(uint8_t *fb, const char *version);
