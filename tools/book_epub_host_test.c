/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 * 中文：EPUB 容器、spine、目录与正文集成测试。
 * English: EPUB container, spine, navigation and text integration tests.
 * 冻结：仅用于主机测试。/ Frozen: Host tests only.
 */
#include "book_epub.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int main(int argc, char **argv) {
    assert(argc > 1);
    for (int a = 1; a < argc; ++a) {
        const char *name = strrchr(argv[a], '/');
        name = name ? name + 1 : argv[a];
        if (!strncmp(name, "cover_guide_", 12)) {
            uint8_t *cover = NULL;
            size_t size = 0;
            bool png = false;
            esp_err_t err = book_epub_cover(argv[a], &cover, &size, &png);
            if (strstr(name, "no_designation") || strstr(name, "unsafe")) {
                assert(err == ESP_ERR_NOT_FOUND && !cover && !size && !png);
            } else {
                const bool svg = strstr(name, "svg") != NULL;
                const char *expected = svg ? "\x89PNG\r\n\x1a\nguide" :
                    (strstr(name, "explicit") ? "\xff\xd8\xff" "explicit" : "\xff\xd8\xffguide");
                assert(err == ESP_OK && cover && png == svg);
                assert(size == strlen(expected) && !memcmp(cover, expected, size));
            }
            free(cover);
            printf("epub guide cover fixture passed: %s\n", name);
            continue;
        }
        book_epub_t *book = NULL;
        if (strstr(argv[a], "/bad_")) {
            assert(book_epub_open(argv[a], &book) != ESP_OK && !book);
            printf("epub rejection passed: %s\n", argv[a]); continue;
        }
        assert(book_epub_open(argv[a], &book) == ESP_OK && book);
        if (strstr(argv[a], "good_nested_nav")) {
            assert(book_epub_navigation_count(book) == 2);
            assert(book_epub_outline_count(book) == 1 && book_epub_outline_row(book, 1) == 0);
            assert(book_epub_outline_item(book, 0).children && !book_epub_outline_item(book, 0).expanded);
            assert(book_epub_subtoc_toggle(book, 0));
            assert(book_epub_outline_count(book) == 2 && book_epub_outline_entry(book, 1) == 1);
            book_outline_item_t child = book_epub_outline_item(book, 1);
            assert(child.depth == 1 && child.number == 0 && !child.children);
            assert(!strcmp(book_epub_navigation_anchor(book, 1), "two"));
            html_text_t text = {0};
            assert(book_epub_load(book, 0, &text) == ESP_OK && text.count == 6);
            assert(!text.blocks[0].page_break_before && text.blocks[2].page_break_before &&
                   text.blocks[4].page_break_before);
            html_text_free(&text);
            book_epub_close(book);
            puts("epub NAV excludes landmarks and retains children of unresolved entries");
            continue;
        }
        if (strstr(argv[a], "good_authored_preface")) {
            const char *labels[] = {"译者序", "第二章 原书标题", "第一章 原书标题"};
            const char *anchors[] = {"preface", "two", "one"};
            const char *headings[] = {"序言原文", "第二章 正文题头", "第一章 正文题头"};
            assert(book_epub_navigation_count(book) == 3);
            for (size_t i = 0; i < 3; ++i) {
                char title[160];
                assert(book_epub_navigation_title(book, i, title, sizeof(title)) == ESP_OK);
                assert(!strcmp(title, labels[i]));
                assert(book_epub_navigation_chapter(book, i) == 0);
                assert(book_epub_navigation_source_offset(book, i) == SIZE_MAX);
                const char *anchor = book_epub_navigation_anchor(book, i);
                assert(anchor && !strcmp(anchor, anchors[i]));
                html_text_t text = {0};
                size_t offset;
                assert(book_epub_load_anchor(book, 0, anchor, &offset, &text) == ESP_OK);
                assert(offset < text.len && !strncmp(text.utf8 + offset, headings[i], strlen(headings[i])));
                html_text_free(&text);
            }
            book_epub_close(book);
            puts("epub authored preface, order and anchors preserved");
            continue;
        }
        if (strstr(argv[a], "good_nav_precise_target")) {
            char title[160];
            assert(book_epub_navigation_count(book) == 1);
            assert(book_epub_navigation_title(book, 0, title, sizeof(title)) == ESP_OK);
            assert(!strcmp(title, "第一章 起点"));
            const char *anchor = book_epub_navigation_anchor(book, 0);
            assert(anchor && !strcmp(anchor, "one"));
            book_epub_close(book);
            puts("epub dual TOC retains the explicit NAV target");
            continue;
        }
        if (strstr(argv[a], "good_dual_samefile_partial_ncx")) {
            assert(book_epub_chapter_count(book) == 1);
            assert(book_epub_navigation_count(book) == 2);
            for (size_t i = 0; i < 2; ++i) {
                assert(book_epub_navigation_chapter(book, i) == 0);
                char title[160];
                assert(book_epub_navigation_title(book, i, title, sizeof(title)) == ESP_OK);
                assert(!strcmp(title, i ? "第二章 继续" : "第一章 起点"));
                assert(book_epub_navigation_anchor(book, i) &&
                       !strcmp(book_epub_navigation_anchor(book, i), i ? "two" : "one"));
            }
            book_epub_close(book);
            printf("epub dual-TOC same-file fixture passed: %s\n", argv[a]);
            continue;
        }
        if (strstr(argv[a], "good_ncx_")) {
            bool corrupt = strstr(argv[a], "corrupt") != NULL;
            assert(book_epub_chapter_count(book) == 4);
            assert(book_epub_navigation_count(book) == (corrupt ? 2 : 4));
            for (size_t i = 0; i < (corrupt ? 2u : 4u); ++i) {
                size_t expected_chapter = corrupt ? i * 2 : i;
                assert(book_epub_navigation_chapter(book, i) == expected_chapter);
                char title[160];
                assert(book_epub_navigation_title(book, i, title, sizeof(title)) == ESP_OK);
                const char *source = corrupt || i % 2 == 0 ? "NCX" : "NAV";
                char expected[32];
                snprintf(expected, sizeof(expected), "%s %u", source,
                         (unsigned)expected_chapter + 1);
                assert(!strcmp(title, expected));
            }
            book_epub_close(book);
            printf("epub partial-navigation fixture passed: %s\n", argv[a]);
            continue;
        }
        if (strstr(argv[a], "good_no_cover")) {
            uint8_t *cover = NULL; size_t cover_size = 0; bool png = false;
            assert(book_epub_cover(argv[a], &cover, &cover_size, &png) == ESP_ERR_NOT_FOUND);
            assert(!cover && !cover_size && !png);
        }
        if (strstr(argv[a], "good_body_")) {
            bool samefile = strstr(argv[a], "samefile") != NULL;
            bool partial = strstr(argv[a], "partial") != NULL;
            bool false_positive = strstr(argv[a], "false_positive") != NULL;
            assert(book_epub_chapter_count(book) == (samefile ? 1 :
                strstr(argv[a], "priority") || strstr(argv[a], "without_nav") ||
                strstr(argv[a], "ideographic") ? 5 : 4));
            assert(book_epub_navigation_count(book) == (samefile ? 2 : 4));
            char title[160];
            assert(book_epub_navigation_title(book, 0, title, sizeof(title)) == ESP_OK);
            bool authored = partial || false_positive || strstr(argv[a], "good_body_priority") != NULL;
            if (authored) {
                assert(!strcmp(title, "Parent & One"));
                assert(book_epub_navigation_source_offset(book, 0) == SIZE_MAX);
                const char *anchor = book_epub_navigation_anchor(book, 0);
                assert(anchor && !strcmp(anchor, "title"));
                assert(book_epub_navigation_title(book, 1, title, sizeof(title)) == ESP_OK);
                assert(!strcmp(title, "Child Two"));
            }
            else assert(!strcmp(title, "第一章 起点"));
            if (!authored) {
                assert(book_epub_navigation_title(book, 1, title, sizeof(title)) == ESP_OK);
                assert(!strcmp(title, strstr(argv[a], "ideographic") ? "第2章　第二站" : "第2章 第二站"));
                for (size_t i = 0; i < (samefile ? 2 : 4); ++i) {
                    size_t chapter = book_epub_navigation_chapter(book, i);
                    size_t source = book_epub_navigation_source_offset(book, i);
                    html_text_t text = {0}; size_t offset = 0;
                    assert(source != SIZE_MAX);
                    assert(book_epub_navigation_anchor(book, i) == NULL);
                    assert(book_epub_load_target(book, chapter, NULL, source, &offset, &text) == ESP_OK);
                    assert(offset < text.len);
                    assert(text.utf8[offset] == (char)0xe7);
                    bool page_start = false;
                    for (size_t j = 0; j < text.count; ++j)
                        if (text.blocks[j].offset == offset) page_start = text.blocks[j].page_break_before;
                    assert(page_start);
                    html_text_free(&text);
                }
            }
            book_epub_close(book); printf("epub fixture passed: %s\n", argv[a]); continue;
        }
        if (strstr(argv[a], "good_multianchor")) {
            assert(book_epub_chapter_count(book) == 1);
            assert(book_epub_navigation_count(book) == 2);
            char first_title[160];
            assert(book_epub_chapter_title(book, 0, first_title, sizeof(first_title)) == ESP_OK);
            assert(!strcmp(first_title, "第一章 起点"));
            for (size_t i = 0; i < 2; ++i) {
                char title[160]; html_text_t text = {0}; size_t offset = 0;
                assert(book_epub_navigation_chapter(book, i) == 0);
                assert(book_epub_navigation_title(book, i, title, sizeof(title)) == ESP_OK);
                assert(!strncmp(title, i ? "第二章" : "第一章", strlen("第一章")));
                const char *anchor = book_epub_navigation_anchor(book, i);
                assert(anchor && !strcmp(anchor, i ? "two" : "one"));
                assert(book_epub_load_anchor(book, 0, anchor, &offset, &text) == ESP_OK);
                assert(offset > 0 && offset < text.len);
                assert(strstr(text.utf8 + offset, i ? "第二章" : "第一章") == text.utf8 + offset);
                html_text_free(&text);
            }
            book_epub_close(book); printf("epub fixture passed: %s\n", argv[a]); continue;
        }
        bool frontmatter = strstr(argv[a], "good_frontmatter") != NULL;
        size_t chapters = frontmatter ? 5 : 4;
        assert(book_epub_chapter_count(book) == chapters);
        assert(book_epub_navigation_count(book) == 4);
        if (strstr(argv[a], "good_paths")) {
            assert(book_epub_outline_count(book) == 3 && book_epub_outline_item(book, 0).children);
            assert(book_epub_subtoc_toggle(book, 0));
            assert(book_epub_outline_count(book) == 4 && book_epub_outline_entry(book, 1) == 1);
            book_outline_item_t item = book_epub_outline_item(book, 1);
            assert(item.depth == 1 && item.number == 0);
        }
        for (size_t i = 0; i < 4; ++i)
            assert(book_epub_navigation_chapter(book, i) == i + (frontmatter ? 1 : 0));
        assert(book_epub_navigation_chapter(book, 4) == SIZE_MAX);
        uint32_t previous = 0;
        for (size_t i = 0; i < chapters; ++i) {
            char title[160]; html_text_t text = {0};
            assert(book_epub_chapter_title(book, i, title, sizeof(title)) == ESP_OK);
            assert(title[0]);
            if (frontmatter && i == 0) assert(!strcmp(title, "作者信息"));
            else if (strstr(argv[a], "good_defaults") ||
                     (frontmatter && i > 0 && (strstr(argv[a], "fallback") || strstr(argv[a], "only"))))
                assert(!strncmp(title, "Chapter ", strlen("Chapter ")));
            else assert(strncmp(title, "第 ", strlen("第 ")));
            if (strstr(argv[a], "good_paths") && i < 2) assert(!strcmp(title, i ? "Child Two" : "Parent & One"));
            if (strstr(argv[a], "good_navfallback") || strstr(argv[a], "good_navrole") ||
                strstr(argv[a], "good_navtype") || strstr(argv[a], "good_navunmarked"))
                assert(!strncmp(title, "NAV ", 4));
            uint32_t offset = book_epub_chapter_byte_offset(book, i);
            assert(i ? offset > previous : offset == 0); previous = offset;
            assert(book_epub_load(book, i, &text) == ESP_OK);
            assert(text.utf8 && text.len && text.blocks && text.count);
            if (strstr(argv[a], "good_resources") && i == 0) {
                assert(text.image_count == 1 && !strcmp(text.images[0], "../images/pic&one.png"));
                uint8_t *image = NULL; size_t size = 0; bool png = false;
                assert(book_epub_image(book, i, text.images[0], &image, &size, &png) == ESP_OK);
                assert(image && size == 12 && png); free(image);
                assert(book_epub_image(book, i, "../images/wrapper.svg", &image, &size, &png) == ESP_OK);
                assert(image && size == 12 && png); free(image);
                assert(book_epub_image(book, i, "../images/pic.gif", &image, &size, &png) == ESP_OK);
                assert(image && size == 35 && !png && !memcmp(image, "GIF89a", 6)); free(image);
                assert(book_epub_image(book, i, "../images/gif-wrapper.svg", &image, &size, &png) == ESP_OK);
                assert(image && size == 35 && !png && !memcmp(image, "GIF89a", 6)); free(image);
                assert(text.blocks[0].align == 1);
            }
            html_text_free(&text);
        }
        assert(book_epub_total_bytes(book) > previous);
        book_epub_close(book); printf("epub fixture passed: %s\n", argv[a]);
    }
    puts("epub host tests passed");
}
