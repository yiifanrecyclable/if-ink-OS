/* SPDX-License-Identifier: Apache-2.0 */
#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "epdiy.h"

enum { UI_PREPARE_SPLASH_MIN_MS = 3500, UI_PREPARE_SPLASH_BUDGET_MS = 5000 };

void ui_setup_brand_draw(uint8_t *fb);
EpdRect ui_setup_nav_rect(bool next);
void ui_setup_nav_draw(uint8_t *fb, bool previous);

/// 使用内建字体绘制启动准备页。/ Draw the startup preparation screen with the built-in face.
void ui_prepare_splash_draw(uint8_t *fb, const char *version);
