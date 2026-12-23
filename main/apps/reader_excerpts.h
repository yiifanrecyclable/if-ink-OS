/* SPDX-License-Identifier: Apache-2.0 */
#pragma once
#include <ctype.h>

enum { EXCERPT_ROW_TOP = 130, EXCERPT_LIST_LINES = 3, EXCERPT_SAVE_HEIGHT = 64 };

static bool reader_excerpt_allowed(void) {
    return !book_excerpt_path(s_path) && s_chapter < book_chapter_count() && !s_note_open;
}

static bool reader_excerpt_marked(size_t hit) {
    for (size_t i = 0; i < s_excerpt_mark_count && s_excerpt_marks[i].start <= hit; ++i)
        if (hit < s_excerpt_marks[i].end) return true;
    return false;
}

static bool reader_word_hit(int x, int y, size_t *offset) {
    EpdRect body = body_rect();
    if (!ui_rect_hit(body,x,y)) return false;
    lock_draw();
    bool hit = book_layout_word_at(s_page,body,s_px,x,y,offset);
    unlock_draw();
    return hit;
}

static EpdRect reader_excerpt_surface(void) {
    bool wide = reader_landscape();
    return (EpdRect){0, 0, wide ? UI_LOCK_HEIGHT : UI_LOCK_WIDTH, wide ? UI_LOCK_WIDTH : UI_LOCK_HEIGHT};
}

static EpdRect excerpt_pager(EpdRect screen) {
    return (EpdRect){0,screen.height-74,screen.width,64};
}

static int excerpt_row_height(void) {
    const int step = reader_dictionary_line_step(reader_dictionary_definition_px());
    return UI_STATUS_SIGNATURE_PX+24+EXCERPT_LIST_LINES*step;
}

static size_t excerpt_rows(EpdRect screen) {
    int rows = (excerpt_pager(screen).y-EXCERPT_ROW_TOP)/excerpt_row_height();
    return rows > 0 ? (size_t)rows : 1;
}

static EpdRect excerpt_row(EpdRect screen, size_t row) {
    const int height = excerpt_row_height();
    return (EpdRect){32,EXCERPT_ROW_TOP+(int)row*height,screen.width-64,height};
}

static EpdRect excerpt_list_close(void) {
    return reader_landscape() ? (EpdRect){18,48,80,72} : ui_nav_subpage_close_rect();
}

static void reader_excerpt_discard(void) {
    free(s_excerpt_rows);
    s_excerpt_rows = NULL;
    s_excerpt_rows_capacity = 0;
    free(s_excerpt_entry);
    s_excerpt_entry = NULL;
    free(s_excerpt_original);
    s_excerpt_original = NULL;
    s_excerpt_panel = EXCERPT_CLOSED;
    s_excerpt_saved_until = 0;
    s_excerpt_confirm = false;
    s_excerpt_jump_from_detail = false;
}

static bool reader_excerpt_reserve(void) {
    if (!s_excerpt_entry)
        s_excerpt_entry = heap_caps_malloc(sizeof(*s_excerpt_entry),MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return s_excerpt_entry != NULL;
}

static void reader_excerpt_read_page(app_ctx_t *ctx) {
    const size_t rows = excerpt_rows(reader_excerpt_surface());
    if (rows > s_excerpt_rows_capacity) {
        book_excerpt_t *grown = heap_caps_realloc(s_excerpt_rows,rows*sizeof(*grown),MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!grown) {
            s_excerpt_count = 0;
            s_excerpt_error = ESP_ERR_NO_MEM;
            return;
        }
        s_excerpt_rows = grown;
        s_excerpt_rows_capacity = rows;
    }
    s_excerpt_error = book_excerpt_list(s_path,s_excerpt_first,s_excerpt_rows,rows,&s_excerpt_count);
    if (s_excerpt_error == ESP_OK && s_excerpt_count && s_excerpt_first >= s_excerpt_count) {
        s_excerpt_first = (s_excerpt_count-1)/rows*rows;
        s_excerpt_error = book_excerpt_list(s_path,s_excerpt_first,s_excerpt_rows,rows,&s_excerpt_count);
    }
    if (!s_excerpt_count) s_excerpt_first = 0;
    if (s_excerpt_error != ESP_OK)
        ui_nav_notice_show(UI_MSG("无法读取摘录，请检查 TF 卡"),ctx->now_ms);
}

static app_redraw_t reader_excerpt_list(app_ctx_t *ctx) {
    reader_excerpt_discard();
    s_excerpt_panel = EXCERPT_LIST;
    s_excerpt_first = s_excerpt_index = 0;
    s_excerpt_media = record_store_media_epoch();
    s_reader_notice[0] = 0;
    reader_show_panel(READER_PANEL_NONE);
    reader_excerpt_read_page(ctx);
    return APP_REDRAW_PAGE;
}

static bool reader_excerpt_page(app_ctx_t *ctx, int direction) {
    if (!direction || s_excerpt_error != ESP_OK) return false;
    const size_t rows = excerpt_rows(reader_excerpt_surface());
    if (direction < 0) {
        if (!s_excerpt_first) return false;
        s_excerpt_first -= rows;
    } else {
        if (s_excerpt_first+rows >= s_excerpt_count) return false;
        s_excerpt_first += rows;
    }
    reader_excerpt_read_page(ctx);
    return true;
}

static size_t excerpt_step(size_t at, size_t limit, int direction) {
    if (at == limit) return at;
    do { at = direction < 0 ? at-1 : at+1; }
    while (at != limit && ((unsigned char)s_text[at] & 0xc0) == 0x80);
    return at;
}

static bool excerpt_punctuation(size_t start, size_t end) {
    size_t bytes;
    uint32_t cp = book_word_cp(s_text+start,s_text+end,&bytes);
    if (cp < 128) return ispunct((int)cp) != 0;
    return cp == 0xb7 || (cp >= 0x2010 && cp <= 0x2027) ||
        (cp >= 0x2030 && cp <= 0x205e) || (cp >= 0x3001 && cp <= 0x3003) ||
        (cp >= 0x3008 && cp <= 0x301f) || cp == 0x30fb ||
        (cp >= 0xff01 && cp <= 0xff0f) || (cp >= 0xff1a && cp <= 0xff20) ||
        (cp >= 0xff3b && cp <= 0xff40) || (cp >= 0xff5b && cp <= 0xff65);
}

static size_t excerpt_clause(size_t at, size_t limit, int direction) {
    const size_t origin = at;
    while (at != limit) {
        size_t next = excerpt_step(at,limit,direction);
        if ((direction > 0 ? next-origin : origin-next) > BOOK_EXCERPT_TEXT_MAX) return origin;
        if (direction > 0 && excerpt_punctuation(at,next)) return next;
        if (direction < 0 && next > limit) {
            size_t previous = excerpt_step(next,limit,-1);
            if (excerpt_punctuation(previous,next)) return next;
        }
        at = next;
    }
    return at;
}

static bool excerpt_move_edge(int side, int step, size_t *start, size_t *end) {
    *start = s_excerpt_entry->offset;
    *end = *start+strlen(s_excerpt_entry->text);
    size_t *edge = side ? end : start;
    const size_t limit = step < 0 ? s_excerpt_left : s_excerpt_right;
    const size_t offset = abs(step) == 2 ? excerpt_clause(*edge,limit,step) : excerpt_step(*edge,limit,step);
    if (offset == *edge) return false;
    *edge = offset;
    return *start < *end && *end-*start <= BOOK_EXCERPT_TEXT_MAX;
}

static void reader_excerpt_highlight(void) {
    size_t start = s_excerpt_entry->offset, end = start+strlen(s_excerpt_entry->text);
    book_layout_selection(s_page,body_rect(),s_px,start,end,&s_excerpt_selection);
    book_selection_t focus;
    size_t next = excerpt_step(s_excerpt_focus_offset,end,1);
    book_layout_selection(s_page,body_rect(),s_px,s_excerpt_focus_offset,next,&focus);
    s_excerpt_focus = focus.count ? focus.rows[0] : s_excerpt_selection.count ?
        reader_dictionary_bounds(&s_excerpt_selection) : body_rect();
}

static bool reader_excerpt_update(size_t start, size_t end, size_t focus, bool follow) {
    if (end <= start || end-start > BOOK_EXCERPT_TEXT_MAX || end > s_text_len) return false;
    // 优先显示最近移动的边界，在换行空白处对准附近的可见字。/ Follow the edited edge, using nearby ink at a wrapped space.
    if (focus < start) focus = start;
    if (focus == end) {
        focus = excerpt_step(end,start,-1);
        while (focus > start && isspace((unsigned char)s_text[focus]))
            focus = excerpt_step(focus,start,-1);
    } else {
        while (focus+1 < end && isspace((unsigned char)s_text[focus])) ++focus;
    }
    if (!reader_excerpt_reserve()) return false;
    size_t previous = s_page;
    lock_draw();
    if (follow) s_page = book_layout_page_for_offset(focus);
    s_excerpt_entry->chapter = (unsigned)s_chapter;
    s_excerpt_entry->offset = start;
    s_excerpt_entry->context = book_excerpt_context(s_text,s_text_len,start,end);
    memcpy(s_excerpt_entry->text,s_text+start,end-start);
    s_excerpt_entry->text[end-start] = 0;
    s_excerpt_focus_offset = focus;
    s_excerpt_text_page = 0;
    reader_excerpt_highlight();
    invalidate_prep();
    unlock_draw();
    if (previous != s_page) prepare_inline_image();
    return true;
}

static bool reader_excerpt_paragraph(size_t hit, size_t *left, size_t *right) {
    if (hit >= s_text_len) return false;
    if (!s_block_count) {
        if (!s_text[hit] || s_text[hit] == '\r' || s_text[hit] == '\n') return false;
        *left = *right = hit;
        while (*left && !strchr("\r\n",s_text[*left-1])) --*left;
        while (*right < s_text_len && !strchr("\r\n",s_text[*right])) ++*right;
        return true;
    }
    for (size_t i = 0; i < s_block_count; ++i) {
        const blk_t *block = &s_blocks[i];
        if (hit < block->offset || hit-block->offset >= block->len) continue;
        if (block->image >= 0 || block->literal || block->table_id) break;
        *left = block->offset;
        *right = block->offset+block->len;
        return true;
    }
    return false;
}

static app_redraw_t reader_excerpt_select(app_ctx_t *ctx, size_t hit) {
    if (!reader_excerpt_allowed() || reader_book_vertical()) return APP_REDRAW_NONE;
    bool editing = reader_excerpt_marked(hit);
    const char *error = editing ? UI_MSG("无法编辑这条摘录") : UI_MSG("无法选取这句话");
    if (!editing) hit = s_dictionary.range.start;
    size_t left, right, start, end;
    if (!reader_excerpt_paragraph(hit,&left,&right)) return reader_note_notice(ctx,error);
    s_excerpt_media = record_store_media_epoch();
    book_excerpt_t *original = NULL;
    if (editing) {
        original = heap_caps_malloc(sizeof(*original),MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!original) return reader_note_notice(ctx,UI_MSG("内存不足，请稍后重试"));
        record_store_lock();
        esp_err_t result = record_store_ready() && s_excerpt_media == record_store_media_epoch() ?
            book_excerpt_at(s_path,s_chapter,s_text,s_text_len,hit,&s_excerpt_index,original) : ESP_ERR_INVALID_STATE;
        record_store_unlock();
        if (result != ESP_OK || original->offset < left || strlen(original->text) > right-original->offset) {
            free(original);
            if (result == ESP_ERR_NOT_FOUND) reader_excerpt_reload_marks();
            return reader_note_notice(ctx,error);
        }
        start = original->offset;
        end = start+strlen(original->text);
    } else {
        if (!book_excerpt_sentence(s_text+left,right-left,hit-left,&start,&end))
            return reader_note_notice(ctx,error);
        start += left;
        end += left;
    }
    s_excerpt_left = left;
    s_excerpt_right = right;
    s_excerpt_edit_origin = reader_page_offset(s_page);
    if (!reader_excerpt_update(start,end,hit,false)) {
        free(original);
        return reader_note_notice(ctx,error);
    }
    s_excerpt_original = original;
    s_dictionary.open = false;
    s_reader_notice[0] = 0;
    s_excerpt_panel = EXCERPT_PREVIEW;
    return APP_REDRAW_PAGE;
}

static EpdRect reader_excerpt_preview(void) {
    EpdRect screen = reader_excerpt_surface(), focus = s_excerpt_focus;
    const int gap = 14+UI_NAV_SHADOW_DEPTH;
    int left = focus.x-gap, right = screen.width-focus.x-focus.width-gap;
    if (reader_landscape() && (left >= 434 || right >= 434)) {
        bool at_left = left >= right;
        int width = at_left ? left : right;
        if (width > 530) width = 530;
        return (EpdRect){at_left ? 0 : screen.width-width,0,width,screen.height};
    }
    int above = focus.y-gap, below = screen.height-focus.y-focus.height-gap;
    bool top = above > below;
    int height = top ? above : below;
    if (height > 414) height = 414;
    return (EpdRect){0,top ? 0 : screen.height-height,screen.width,height};
}

static EpdRect excerpt_action(EpdRect card, int index, int count) {
    const int pad = 18, gap = 12;
    int width = (card.width-2*pad-(count-1)*gap)/count;
    return (EpdRect){card.x+pad+index*(width+gap),card.y+card.height-12-EXCERPT_SAVE_HEIGHT,
                     width,EXCERPT_SAVE_HEIGHT};
}

static void excerpt_button(uint8_t *fb, EpdRect rect, const char *label, bool on) {
    ui_fill_round_rect(fb,rect,9,on ? UI_GRAY_BLACK : UI_GRAY_WHITE);
    if (!on) ui_draw_round_rect(fb,rect,9,UI_GRAY_SECTION_LINE);
    int px = ui_text_fit_px(34,label,rect.width-14,rect.height-12);
    ui_text_fixed_vc(fb,rect.x+rect.width/2,rect.y+rect.height/2,px,label,EPD_DRAW_ALIGN_CENTER,on);
}

static void excerpt_header_label(uint8_t *fb, EpdRect rect, const char *label) {
    int px = ui_text_fit_px(28,label,rect.width-6,rect.height-8);
    ui_text_fixed_vc(fb,rect.x+rect.width/2,rect.y+rect.height/2,px,label,EPD_DRAW_ALIGN_CENTER,false);
}

static EpdRect excerpt_preview_text(EpdRect card) {
    return (EpdRect){card.x+24,card.y+70,card.width-48,card.height-154};
}

static EpdRect excerpt_detail_pager(EpdRect screen) {
    EpdRect pager = excerpt_pager(screen);
    pager.y = excerpt_action(screen,0,3).y-pager.height-10;
    return pager;
}

static EpdRect excerpt_detail_text(EpdRect screen) {
    const int top = 177;
    return (EpdRect){36,top,screen.width-72,excerpt_detail_pager(screen).y-top-8};
}

static EpdRect excerpt_card_pager(EpdRect area) {
    return (EpdRect){area.x,area.y+area.height-42,area.width,42};
}

static EpdRect excerpt_jump_control(int button) {
    EpdRect band = reader_note_footer();
    EpdRect rect = excerpt_action(band,button,2);
    rect.height = 50;
    rect.y = band.y+(band.height-rect.height)/2;
    return rect;
}

static void excerpt_draw_line(uint8_t *fb, int x, int cy, int px, int width,
                              dictionary_definition_line_t line, bool shorten, bool justify) {
    char row[1024];
    size_t n = (size_t)(line.end-line.start);
    if (n > sizeof(row)-4) {
        n = sizeof(row)-4;
        while (n && ((unsigned char)line.start[n] & 0xc0) == 0x80) --n;
        shorten = true;
    }
    memcpy(row,line.start,n);
    row[n] = 0;
    if (shorten) {
        fit_ttf_text(row,px,width-ttf_text_width_px(px,"…"));
        strlcat(row,"…",sizeof(row));
    }
    int above, below;
    ttf_measure_line_px(px,row,&above,&below);
    int baseline = cy+(above-below)/2;
    int previous=ttf_set_stroke_adjust(reader_stroke());
    if (justify && line.wrapped && !shorten)
        ttf_draw_text_px_fitted(fb,x,baseline,px,row,0,width,dictionary_definition_english(row),0,15);
    else
        ttf_draw_text_px(fb,x,baseline,px,row,EPD_DRAW_ALIGN_LEFT,0,15);
    ttf_set_stroke_adjust(previous);
}

static void excerpt_draw_text(uint8_t *fb, EpdRect area, const char *text, bool detail) {
    const char *at = text, *end = text+strlen(text);
    int px = detail ? s_px : s_px*4/5;
    if (!detail && px > 46) px = 46;
    if (!detail && px < 26) px = 26;
    const int step = px+8;
    unsigned lines = 0;
    for (const char *p = at; p < end; ++lines)
        p = dictionary_definition_line(text,p,end,px,area.width,false,0).next;
    unsigned per_page = area.height > step ? (unsigned)(area.height/step) : 1;
    if (!detail && lines > per_page && area.height >= 42+step)
        per_page = (unsigned)((area.height-42)/step);
    s_excerpt_text_pages = lines ? (lines+per_page-1)/per_page : 1;
    if (s_excerpt_text_page >= s_excerpt_text_pages) s_excerpt_text_page = s_excerpt_text_pages-1;
    for (unsigned i = 0; i < s_excerpt_text_page*per_page && at < end; ++i)
        at = dictionary_definition_line(text,at,end,px,area.width,false,0).next;
    for (unsigned i = 0; i < per_page && at < end; ++i) {
        dictionary_definition_line_t line = dictionary_definition_line(text,at,end,px,area.width,false,0);
        excerpt_draw_line(fb,area.x,area.y+(int)i*step+step/2,px,area.width,line,false,detail);
        at = line.next;
    }
    if (!detail && s_excerpt_text_pages > 1)
        ui_nav_draw_pager_band(fb,excerpt_card_pager(area),0,NULL,s_excerpt_text_page,s_excerpt_text_pages);
}

static bool reader_excerpt_text_turn(int direction) {
    if (direction < 0 && s_excerpt_text_page) --s_excerpt_text_page;
    else if (direction > 0 && s_excerpt_text_page+1 < s_excerpt_text_pages) ++s_excerpt_text_page;
    else return false;
    return true;
}

static void excerpt_draw_heading(uint8_t *fb, EpdRect screen) {
    reader_status(fb,s_book_title,reader_landscape());
    if (!reader_landscape()) {
        ui_nav_subpage_header(fb,UI_MSG("阅读摘录"),reader_px(UI_TEXT_TITLE));
        return;
    }
    EpdRect close = excerpt_list_close();
    ui_text_fixed_vc(fb,close.x+close.width/2,close.y+close.height/2,43,"×",EPD_DRAW_ALIGN_CENTER,false);
    ui_text_fixed_vc(fb,screen.width/2,84,35,UI_MSG("阅读摘录"),EPD_DRAW_ALIGN_CENTER,false);
    ui_hairline(fb,121,0,screen.width,UI_GRAY_SECTION_LINE);
}

static EpdRect excerpt_sheet(EpdRect screen) {
    return (EpdRect){0,screen.height-182,screen.width,182};
}

static EpdRect excerpt_sheet_close(EpdRect sheet) {
    return (EpdRect){sheet.width-88,sheet.y+6,76,66};
}

static void excerpt_draw_sheet(uint8_t *fb, EpdRect screen) {
    EpdRect sheet = excerpt_sheet(screen), close = excerpt_sheet_close(sheet);
    ui_fade_region(fb,(EpdRect){0,UI_STATUS_HEIGHT,screen.width,sheet.y-UI_STATUS_HEIGHT},0x99);
    reader_dictionary_shadow(fb,sheet,false);
    epd_fill_rect(sheet,UI_GRAY_WHITE,fb);
    ui_hairline(fb,sheet.y,0,sheet.width,UI_GRAY_SECTION_LINE);
    const char *title = UI_MSG("阅读摘录");
    if (s_excerpt_confirm)
        title = s_excerpt_count == 1 ? UI_MSG("删除最后一条摘录及文档？") : UI_MSG("删除这条摘录？");
    excerpt_header_label(fb,(EpdRect){88,sheet.y+12,sheet.width-176,54},title);
    excerpt_header_label(fb,close,"×");
    excerpt_button(fb,excerpt_action(sheet,0,2),s_excerpt_confirm ? UI_MSG("取消") : UI_MSG("跳转至原文"),false);
    excerpt_button(fb,excerpt_action(sheet,1,2),s_excerpt_confirm ? UI_MSG("确认删除") : UI_MSG("删除"),false);
}

static void excerpt_entry_caption(char *out, size_t capacity, const book_excerpt_t *entry) {
    if (entry->date[0]) ui_snprintf(out,capacity,"%s · %s",entry->date,entry->label);
    else copy_text(out,capacity,entry->label);
}

static void excerpt_draw_list(uint8_t *fb, EpdRect screen) {
    size_t rows = excerpt_rows(screen);
    if (!s_excerpt_count || s_excerpt_error != ESP_OK) {
        const char *label = s_excerpt_error != ESP_OK ? UI_MSG("无法读取摘录，请检查 TF 卡") :
            book_kind() == BOOK_KIND_MARKDOWN ? UI_MSG("本文档还没有摘录") : UI_MSG("本书还没有摘录");
        ui_text_fixed_vc(fb,screen.width/2,screen.height/2,30,label,EPD_DRAW_ALIGN_CENTER,false);
    } else {
        const int px = reader_dictionary_definition_px();
        const int step = reader_dictionary_line_step(px);
        for (size_t i = 0; i < rows && s_excerpt_first+i < s_excerpt_count; ++i) {
            EpdRect row = excerpt_row(screen,i);
            const book_excerpt_t *entry = &s_excerpt_rows[i];
            char label[sizeof(entry->label)+16];
            excerpt_entry_caption(label,sizeof(label),entry);
            fit_fixed_text(label,UI_STATUS_SIGNATURE_PX,row.width);
            ui_text_fixed_vc(fb,row.x,row.y+UI_STATUS_SIGNATURE_PX/2+8,UI_STATUS_SIGNATURE_PX,
                             label,EPD_DRAW_ALIGN_LEFT,false);
            const char *at = entry->text, *end = at+strlen(at);
            for (int j = 0; j < EXCERPT_LIST_LINES && at < end; ++j) {
                dictionary_definition_line_t line = dictionary_definition_line(entry->text,at,end,px,row.width,false,0);
                int cy = row.y+UI_STATUS_SIGNATURE_PX+16+j*step+step/2;
                excerpt_draw_line(fb,row.x,cy,px,row.width,line,j+1 == EXCERPT_LIST_LINES && line.next < end,false);
                at = line.next;
            }
            ui_hairline(fb,row.y+row.height-1,row.x,row.width,UI_GRAY_ITEM_LINE);
        }
    }
    size_t pages = s_excerpt_count ? 1+(s_excerpt_count-1)/rows : 1;
    ui_nav_draw_pager_band(fb,excerpt_pager(screen),(int)s_excerpt_count,UI_MSG("条摘录"),
                           (int)(s_excerpt_first/rows),(int)pages);
}

static void excerpt_draw_preview(uint8_t *fb, EpdRect screen) {
    reader_dictionary_backdrop(fb,&s_excerpt_selection);
    EpdRect card = reader_excerpt_preview();
    reader_dictionary_shadow(fb,card,card.width < screen.width);
    epd_fill_rect(card,UI_GRAY_WHITE,fb);
    EpdRect center = excerpt_dictionary_action(card);
    if (s_excerpt_saved_until) {
        excerpt_header_label(fb,center,UI_MSG("摘录已保存"));
    } else {
        for (int side = 0; side < 2; ++side) {
            for (int step = -2; step <= 2; ++step) {
                if (!step) continue;
                size_t start, end;
                bool enabled = excerpt_move_edge(side,step,&start,&end);
                reader_range_draw_arrow(fb,reader_range_arrow_rect(card,side,step),step,enabled);
            }
        }
        draw_excerpt_range_label(fb,center,UI_MSG("摘录整段"));
        excerpt_button(fb,excerpt_action(card,0,2),UI_MSG("取消"),false);
        excerpt_button(fb,excerpt_action(card,1,2),UI_MSG("保存摘录"),true);
    }
    excerpt_draw_text(fb,excerpt_preview_text(card),s_excerpt_entry->text,false);
}

static void draw_reader_excerpt(uint8_t *fb) {
    enum EpdRotation previous = epd_get_rotation();
    if (reader_landscape()) reader_set_landscape_rotation();
    EpdRect screen = reader_excerpt_surface();
    if (s_excerpt_panel == EXCERPT_PREVIEW) {
        excerpt_draw_preview(fb,screen);
    } else if (s_excerpt_panel) {
        ui_clear_page(fb);
        excerpt_draw_heading(fb,screen);
        if (s_excerpt_panel == EXCERPT_DETAIL) {
            char label[sizeof(s_excerpt_entry->label)+16];
            excerpt_entry_caption(label,sizeof(label),s_excerpt_entry);
            fit_fixed_text(label,UI_STATUS_SIGNATURE_PX,screen.width-72);
            ui_text_fixed_vc(fb,36,147,UI_STATUS_SIGNATURE_PX,label,EPD_DRAW_ALIGN_LEFT,false);
            excerpt_draw_text(fb,excerpt_detail_text(screen),s_excerpt_entry->text,true);
            if (s_excerpt_text_pages > 1)
                ui_nav_draw_pager_band(fb,excerpt_detail_pager(screen),0,NULL,s_excerpt_text_page,s_excerpt_text_pages);
            const char *labels[] = {UI_MSG("返回"),UI_MSG("删除"),UI_MSG("跳转原文")};
            for (int i = 0; i < 3; ++i) excerpt_button(fb,excerpt_action(screen,i,3),labels[i],false);
            if (s_excerpt_confirm) excerpt_draw_sheet(fb,screen);
        } else {
            excerpt_draw_list(fb,screen);
            if (s_excerpt_panel == EXCERPT_ACTIONS) excerpt_draw_sheet(fb,screen);
        }
    } else if (s_excerpt_jump) {
        EpdRect footer = reader_note_footer();
        epd_fill_rect(footer,UI_GRAY_WHITE,fb);
        ui_hairline(fb,footer.y,0,footer.width,UI_GRAY_SECTION_LINE);
        excerpt_button(fb,excerpt_jump_control(0),UI_MSG("返回摘录"),false);
        excerpt_button(fb,excerpt_jump_control(1),UI_MSG("从这里继续"),true);
    }
    if (s_excerpt_panel && s_reader_notice[0]) {
        int width = screen.width < 560 ? screen.width-80 : 480;
        EpdRect notice = {(screen.width-width)/2,8,width,42};
        ui_fill_round_rect(fb,notice,13,UI_GRAY_BLACK);
        int px = ui_text_fit_px(26,s_reader_notice,width-22,35);
        ui_text_fixed_vc(fb,screen.width/2,notice.y+21,px,s_reader_notice,EPD_DRAW_ALIGN_CENTER,true);
    }
    epd_set_rotation(previous);
}

static app_redraw_t reader_excerpt_jump_action(app_ctx_t *ctx, bool keep) {
    size_t chapter = keep ? s_chapter : s_excerpt_origin_chapter;
    size_t offset = keep ? reader_page_offset(s_page) : s_excerpt_origin_offset;
    s_excerpt_jump = false;
    if (!load_chapter_at(ctx,chapter,offset,false,NULL,SIZE_MAX,CHAPTER_LEAVE_NOTE,NULL)) {
        s_excerpt_jump = true;
        return reader_note_notice(ctx,UI_MSG("无法打开原文"));
    }
    if (keep) {
        reader_excerpt_discard();
        save_progress();
    } else {
        s_excerpt_panel = s_excerpt_jump_from_detail ? EXCERPT_DETAIL : EXCERPT_LIST;
        s_excerpt_confirm = false;
        if (s_excerpt_panel == EXCERPT_LIST) reader_excerpt_read_page(ctx);
    }
    return APP_REDRAW_PAGE;
}

static app_redraw_t reader_excerpt_open_original(app_ctx_t *ctx) {
    size_t chapter = s_excerpt_entry->chapter;
    if (chapter >= book_chapter_count())
        return reader_note_notice(ctx,UI_MSG("无法确认摘录在原文中的位置"));
    save_progress();
    s_excerpt_origin_chapter = s_chapter;
    s_excerpt_origin_offset = reader_page_offset(s_page);
    s_excerpt_jump_from_detail = s_excerpt_panel == EXCERPT_DETAIL;
    s_excerpt_jump = true;
    if (!load_chapter_at(ctx,chapter,0,false,NULL,SIZE_MAX,CHAPTER_EXCERPT,NULL)) {
        s_excerpt_jump = false;
        return reader_note_notice(ctx,s_message);
    }
    s_excerpt_panel = EXCERPT_CLOSED;
    return APP_REDRAW_PAGE;
}

static void reader_excerpt_back(void) {
    s_reader_notice[0] = 0;
    if (s_excerpt_panel == EXCERPT_DETAIL || s_excerpt_panel == EXCERPT_ACTIONS) {
        if (s_excerpt_panel != EXCERPT_DETAIL || !s_excerpt_confirm)
            s_excerpt_panel = EXCERPT_LIST;
        s_excerpt_confirm = false;
        return;
    }
    if (s_excerpt_panel == EXCERPT_PREVIEW) {
        size_t page = book_layout_page_for_offset(s_excerpt_edit_origin);
        if (page != s_page) {
            s_page = page;
            invalidate_prep();
            prepare_inline_image();
        }
    }
    reader_excerpt_discard();
}

static void excerpt_block_heading(char *out, size_t capacity, const blk_t *block) {
    size_t bytes = block->len < capacity ? block->len : capacity-1;
    while (bytes && bytes < block->len && ((unsigned char)s_text[block->offset+bytes]&0xc0) == 0x80)
        --bytes;
    memcpy(out,s_text+block->offset,bytes);
    out[bytes] = 0;
}

static void reader_excerpt_heading(book_excerpt_t *entry) {
    char chapter[BOOK_SUBTOC_TITLE_BYTES] = "", parent[BOOK_SUBTOC_TITLE_BYTES] = "";
    entry->section_chapter = entry->chapter;
    entry->section_offset = 0;
    if (book_kind() == BOOK_KIND_EPUB) {
        unsigned target = 0;
        for (size_t i=0; i<s_block_count && s_blocks[i].offset<=entry->offset; ++i)
            if (s_blocks[i].toc_entry) target = s_blocks[i].toc_entry;
        (void)book_excerpt_epub_heading(entry->chapter,target,parent,chapter,
                                       &entry->section_chapter,&entry->section_offset);
    } else if (book_kind() == BOOK_KIND_MARKDOWN) {
        size_t at = 0, heading = SIZE_MAX;
        for (; at<s_block_count && s_blocks[at].offset<=entry->offset; ++at)
            if (s_blocks[at].heading_level) heading = at;
        if (heading != SIZE_MAX) {
            const blk_t *leaf = &s_blocks[heading];
            excerpt_block_heading(chapter,sizeof(chapter),leaf);
            entry->section_offset = leaf->offset+1;
            while (heading) {
                const blk_t *block = &s_blocks[--heading];
                if (block->heading_level && block->heading_level < leaf->heading_level) {
                    excerpt_block_heading(parent,sizeof(parent),block);
                    break;
                }
            }
        }
    }
    if (!chapter[0]) (void)book_chapter_title(entry->chapter,chapter,sizeof(chapter));
    if (!chapter[0]) copy_text(chapter,sizeof(chapter),s_book_title);
    const size_t title_space = sizeof(entry->label)-24;
    size_t used = 0;
    if (parent[0]) {
        copy_text(entry->label,title_space/2,parent);
        used = strlen(entry->label);
        entry->label[used++] = '/';
    }
    copy_text(entry->label+used,title_space-used,chapter);
    for (char *p=entry->label; *p; ++p)
        if ((unsigned char)*p < 32) *p = ' ';
}

static app_redraw_t reader_excerpt_save(app_ctx_t *ctx) {
    if (!s_excerpt_original) {
        reader_excerpt_heading(s_excerpt_entry);
        s_excerpt_entry->date[0] = 0;
        time_t now = time(NULL);
        struct tm local;
        if (now >= 1704067200 && app_zone_localtime(app_settings_time_zone(),now,&local))
            strftime(s_excerpt_entry->date,sizeof(s_excerpt_entry->date),"%Y-%m-%d",&local);
    }
    record_store_lock();
    esp_err_t result = ESP_ERR_INVALID_STATE;
    if (record_store_ready() && s_excerpt_media == record_store_media_epoch()) {
        result = s_excerpt_original ? book_excerpt_replace(s_path,s_excerpt_index,s_excerpt_original,s_excerpt_entry) :
                                     book_excerpt_save(s_path,s_excerpt_entry);
    }
    record_store_unlock();
    if (result != ESP_OK)
        return reader_note_notice(ctx,result == ESP_ERR_NOT_FOUND ? UI_MSG("摘录已有变化，请重新打开") :
                                  result == ESP_ERR_INVALID_SIZE ? UI_MSG("本书摘录文件已满") :
                                  UI_MSG("摘录保存失败，请检查 TF 卡"));
    s_excerpt_archive_missing = false;
    reader_excerpt_reload_marks();
    s_reader_notice[0] = 0;
    s_excerpt_saved_until = ctx->now_ms+READER_FEEDBACK_MS;
    return APP_REDRAW_PAGE;
}

static bool reader_excerpt_in(EpdRect rect, const ui_gesture_event_t *event) {
    return ui_rect_hit(rect,event->x0,event->y0) && ui_rect_hit(rect,event->x,event->y);
}

static app_redraw_t excerpt_extend_to_word(app_ctx_t *ctx, EpdRect card, const ui_gesture_event_t *event) {
    if (s_excerpt_saved_until || ui_rect_hit(card,event->x0,event->y0) || ui_rect_hit(card,event->x,event->y))
        return APP_REDRAW_NONE;
    size_t hit;
    if (!reader_word_hit(event->x0,event->y0,&hit) || hit < s_excerpt_left || hit >= s_excerpt_right)
        return APP_REDRAW_NONE;
    size_t start = s_excerpt_entry->offset, end = start+strlen(s_excerpt_entry->text);
    if (hit >= start && hit < end) return APP_REDRAW_NONE;

    const char *paragraph = s_text+s_excerpt_left;
    const size_t length = s_excerpt_right-s_excerpt_left;
    const size_t local = hit-s_excerpt_left;
    char word[DICTIONARY_WORD_MAX];
    dictionary_range_t range;
    if (!dictionary_word_range(paragraph,length,local,word,&range)) return APP_REDRAW_NONE;
    if ((unsigned char)word[0] >= 0x80) {
        char name[DICTIONARY_NAME_MAX];
        dictionary_default("zh",app_settings_dictionary_default(true),name);
        if (name[0])
            (void)dictionary_lookup_range(name,paragraph,length,local,word,s_dictionary.definition,&range);
    }
    const bool before = hit < start;
    if (before) start = s_excerpt_left+range.start;
    else end = s_excerpt_left+range.end;
    if (end-start > BOOK_EXCERPT_TEXT_MAX)
        return reader_note_notice(ctx,UI_MSG("这段文字太长，请缩小摘录范围"));
    return reader_excerpt_update(start,end,before ? start : end,true) ? APP_REDRAW_PAGE : APP_REDRAW_NONE;
}

static app_redraw_t excerpt_preview_event(app_ctx_t *ctx, const ui_gesture_event_t *event) {
    EpdRect card = reader_excerpt_preview();
    if (event->type == UI_GESTURE_LONG_PRESS) return excerpt_extend_to_word(ctx,card,event);
    if (s_excerpt_saved_until || reader_excerpt_in(excerpt_action(card,0,2),event)) {
        reader_excerpt_back();
        return APP_REDRAW_PAGE;
    }
    if (reader_excerpt_in(excerpt_action(card,1,2),event)) return reader_excerpt_save(ctx);
    if (reader_excerpt_in(excerpt_dictionary_action(card),event)) {
        size_t focus = s_excerpt_focus_offset;
        if (s_excerpt_right-s_excerpt_left > BOOK_EXCERPT_TEXT_MAX)
            return reader_note_notice(ctx,UI_MSG("这段文字太长，请缩小摘录范围"));
        return reader_excerpt_update(s_excerpt_left,s_excerpt_right,focus,false) ? APP_REDRAW_PAGE : APP_REDRAW_NONE;
    }
    for (int side = 0; side < 2; ++side) {
        for (int step = -2; step <= 2; ++step) {
            if (!step || !reader_excerpt_in(reader_range_arrow_rect(card,side,step),event)) continue;
            size_t start, end;
            if (!excerpt_move_edge(side,step,&start,&end)) return APP_REDRAW_NONE;
            return reader_excerpt_update(start,end,side ? end : start,true) ?
                APP_REDRAW_PAGE : APP_REDRAW_NONE;
        }
    }
    EpdRect pager = excerpt_card_pager(excerpt_preview_text(card));
    for (int dir = -1; dir <= 1; dir += 2)
        if (s_excerpt_text_pages > 1 && reader_excerpt_in(ui_nav_pager_button(pager,dir),event) &&
            reader_excerpt_text_turn(dir)) return APP_REDRAW_PAGE;
    return APP_REDRAW_NONE;
}

static app_redraw_t excerpt_sheet_event(app_ctx_t *ctx, EpdRect screen, const ui_gesture_event_t *event) {
    EpdRect sheet = excerpt_sheet(screen);
    if (reader_excerpt_in(excerpt_sheet_close(sheet),event) ||
        (event->y0 < sheet.y && event->y < sheet.y)) {
        reader_excerpt_back();
        return APP_REDRAW_PAGE;
    }
    if (reader_excerpt_in(excerpt_action(sheet,0,2),event)) {
        if (!s_excerpt_confirm) return reader_excerpt_open_original(ctx);
        s_excerpt_confirm = false;
        return APP_REDRAW_PAGE;
    }
    if (!reader_excerpt_in(excerpt_action(sheet,1,2),event)) return APP_REDRAW_NONE;
    if (!s_excerpt_confirm) {
        s_excerpt_confirm = true;
        return APP_REDRAW_PAGE;
    }
    record_store_lock();
    esp_err_t result = record_store_ready() && s_excerpt_media == record_store_media_epoch() ?
        book_excerpt_delete(s_path,s_excerpt_index,s_excerpt_entry) : ESP_ERR_INVALID_STATE;
    record_store_unlock();
    s_excerpt_confirm = false;
    if (result != ESP_OK) return reader_note_notice(ctx,UI_MSG("无法删除这条摘录"));
    reader_excerpt_reload_marks();
    s_excerpt_panel = EXCERPT_LIST;
    reader_excerpt_read_page(ctx);
    return APP_REDRAW_PAGE;
}

static app_redraw_t reader_excerpt_event(app_ctx_t *ctx, const ui_gesture_event_t *input) {
    bool hold = input->type == UI_GESTURE_LONG_PRESS;
    if (input->type != UI_GESTURE_TAP && !(hold && (s_excerpt_panel == EXCERPT_LIST ||
                                                   s_excerpt_panel == EXCERPT_PREVIEW))) return APP_REDRAW_NONE;
    ui_gesture_event_t event = *input;
    if (reader_landscape()) {
        reader_landscape_point(&event.x0,&event.y0);
        reader_landscape_point(&event.x,&event.y);
    }
    EpdRect screen = reader_excerpt_surface();
    if (s_excerpt_jump) {
        for (int i = 0; i < 2; ++i)
            if (reader_excerpt_in(excerpt_jump_control(i),&event)) return reader_excerpt_jump_action(ctx,i != 0);
        return APP_REDRAW_NONE;
    }
    if (s_excerpt_panel == EXCERPT_PREVIEW) return excerpt_preview_event(ctx,&event);
    if (s_excerpt_panel == EXCERPT_ACTIONS || s_excerpt_confirm)
        return excerpt_sheet_event(ctx,screen,&event);
    const bool detail = s_excerpt_panel == EXCERPT_DETAIL;
    if (detail) {
        if (reader_excerpt_in(excerpt_action(screen,2,3),&event)) return reader_excerpt_open_original(ctx);
        if (reader_excerpt_in(excerpt_action(screen,1,3),&event)) {
            s_excerpt_confirm = true;
            return APP_REDRAW_PAGE;
        }
    }
    if (!hold && (reader_excerpt_in(excerpt_list_close(),&event) ||
        (detail && reader_excerpt_in(excerpt_action(screen,0,3),&event)))) {
        reader_excerpt_back();
        return APP_REDRAW_PAGE;
    }
    if (!hold)
        for (int dir = -1; dir <= 1; dir += 2)
            if (reader_excerpt_in(ui_nav_pager_button(detail ? excerpt_detail_pager(screen) : excerpt_pager(screen),dir),&event)) {
                bool changed = detail ?
                    reader_excerpt_text_turn(dir) : reader_excerpt_page(ctx,dir);
                return changed ? APP_REDRAW_PAGE : APP_REDRAW_NONE;
            }
    if (s_excerpt_panel != EXCERPT_LIST || s_excerpt_error != ESP_OK) return APP_REDRAW_NONE;
    size_t rows = excerpt_rows(screen);
    for (size_t row = 0; row < rows && s_excerpt_first+row < s_excerpt_count; ++row) {
        if (!reader_excerpt_in(excerpt_row(screen,row),&event)) continue;
        if (!reader_excerpt_reserve())
            return reader_note_notice(ctx,UI_MSG("内存不足，请稍后重试"));
        *s_excerpt_entry = s_excerpt_rows[row];
        s_excerpt_index = s_excerpt_first+row;
        s_excerpt_text_page = 0;
        s_excerpt_panel = hold ? EXCERPT_ACTIONS : EXCERPT_DETAIL;
        return APP_REDRAW_PAGE;
    }
    return APP_REDRAW_NONE;
}
