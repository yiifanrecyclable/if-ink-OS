/* SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 * 中文：阅读目录独立页面的布局、绘制与命中定义。
 * English: Layout, rendering and hit testing for the standalone reading directory.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>
#include "epdiy.h"

#define BOOK_TOC_ROWS (book_toc_visible_rows())
int book_toc_visible_rows(void);
#define BOOK_TOC_PREV (-3)
#define BOOK_TOC_NEXT (-4)
#define BOOK_TOC_SKIP_PREV (-5)
#define BOOK_TOC_SKIP_NEXT (-6)
#define BOOK_TOC_JUMP (-7)
#define BOOK_TOC_JUMP_CANCEL (-8)
#define BOOK_TOC_JUMP_CONFIRM (-9)
#define BOOK_TOC_JUMP_TRACK (-10)
#define BOOK_TOC_START (-11)
#define BOOK_TOC_CHILD_BASE 8192
#define BOOK_TOC_TOGGLE_BASE 16384
#define BOOK_TOC_EPUB_EXPAND_RIGHT 80

int book_toc_pages(size_t chapters);
size_t book_toc_entry_count(void);
int book_toc_entry_target(size_t index);
int book_toc_entry_action(size_t index, uint16_t x);
size_t book_toc_target_chapter(int target);
void book_toc_target_label(int target, char *title, size_t cap);
const char *book_toc_expander(int target);
unsigned book_toc_target_number(int target);
int book_toc_target_indent(int target);
int book_toc_compact_title_x(int number_x, int old_title_x, int caption_px);
size_t book_toc_epub_position(size_t authored, size_t chapter);
int book_toc_hit(uint16_t x, uint16_t y, int page, size_t chapters);
int book_toc_jump_hit(uint16_t x, uint16_t y);
int book_toc_jump_percent(uint16_t x);
int book_toc_page_from_percent(int percent, int pages);
EpdRect book_toc_row_rect(int row);
void book_toc_render(uint8_t *fb, size_t chapters,
                     size_t current, int page, const char *message);
void book_toc_render_jump(uint8_t *fb, size_t chapters, int percent);

/// 仅更新目录百分比、轨道和目标信息，不改目录正文。/ Update only jump percentage, track and target details.
void book_toc_render_jump_preview(uint8_t *fb,size_t chapters,int percent);
EpdRect book_toc_jump_preview_area(void);
