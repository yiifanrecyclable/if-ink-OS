/* SPDX-License-Identifier: Apache-2.0
 * EPUB 分部的补充目录视图。/ Supplemental EPUB section outline.
 */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define BOOK_SUBTOC_TITLE_BYTES 128
#define BOOK_SUBTOC_MAX 256

typedef enum {
    BOOK_SUBTOC_IDLE,
    BOOK_SUBTOC_WORK,
    BOOK_SUBTOC_REDRAW,
} book_subtoc_update_t;

typedef struct {
    uint16_t chapter;
    char title[BOOK_SUBTOC_TITLE_BYTES];
} book_subheading_t;

typedef struct {
    const book_subheading_t *items;
    size_t count, parent;
    bool pending;
} book_subtoc_view_t;

typedef struct {
    unsigned depth, number;
    bool children, expanded;
} book_outline_item_t;
