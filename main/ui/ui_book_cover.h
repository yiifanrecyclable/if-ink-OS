/* SPDX-License-Identifier: Apache-2.0 */
#pragma once

#include "epdiy.h"

/// 在绘制好的封面上清理圆角并描边。/ Clip the corners and outline the finished cover.
void ui_book_cover_frame(uint8_t *fb, EpdRect rect);

/// 保留圆角外背景的描边，用于已裁角的封面。/ Outline a clipped cover, preserving the background outside its corners.
int ui_book_cover_radius(EpdRect rect);
void ui_book_cover_outline(uint8_t *fb, EpdRect rect);
