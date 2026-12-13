/* SPDX-License-Identifier: Apache-2.0 */
#include "app.h"
#include "dictionary_definition_ui.h"
#include "dictionary_pronunciation_ui.h"
#include "offline_dictionary.h"
#include "read_pico_sd.h"
#include "settings.h"
#include "ui_dictionary_catalog.h"
#include "ui_menu.h"
#include "ui_nav.h"
#include "ui_text_input.h"

typedef enum {
    LOOKUP_EMPTY, LOOKUP_NO_CARD, LOOKUP_NO_DICTIONARY, LOOKUP_FOUND,
    LOOKUP_NOT_FOUND, LOOKUP_INVALID,
} lookup_state_t;

static struct {
    ui_text_input_t input;
    char draft[DICTIONARY_WORD_MAX], query[DICTIONARY_WORD_MAX], key[DICTIONARY_WORD_MAX];
    char name[DICTIONARY_NAME_MAX], next[DICTIONARY_NAME_MAX];
    char pronunciation[DICTIONARY_PRONUNCIATION_MAX], definition[DICTIONARY_TEXT_MAX];
    bool editing, chinese, media_refresh;
    lookup_state_t state;
    int page, pages;
} s_lookup;

static const EpdRect query_box = {36, UI_PAGE_Y(173), 612, 84};
static const EpdRect dictionary_box = {36, UI_PAGE_Y(263), 612, 64};
static const EpdRect install_box = {142, UI_PAGE_Y(528), 400, 72};
enum { TEXT_LEFT = 36, TEXT_WIDTH = UI_LOCK_WIDTH - 2*TEXT_LEFT, PAGER_Y = UI_NAV_TOP-47 };

static void edit_query(void) {
    strcpy(s_lookup.draft,s_lookup.query);
    ui_text_input_open(&s_lookup.input,s_lookup.draft,sizeof(s_lookup.draft),true,false,
        s_lookup.state == LOOKUP_EMPTY || s_lookup.chinese ? UI_INPUT_CHINESE : UI_INPUT_ENGLISH);
    s_lookup.editing = true;
}

static void reset_result(lookup_state_t state) {
    s_lookup.state = state;
    s_lookup.name[0] = s_lookup.next[0] = 0;
    s_lookup.pronunciation[0] = s_lookup.definition[0] = 0;
    s_lookup.page = 0;
    s_lookup.pages = 1;
}

static void lookup(bool use_default) {
    s_lookup.media_refresh = false;
    read_pico_sd_info_t card = {0};
    read_pico_sd_get_info(&card);
    if (!card.mounted) {
        reset_result(LOOKUP_NO_CARD);
        return;
    }
    const char *source = s_lookup.chinese ? "zh" : "en";
    if (use_default)
        dictionary_default(source, app_settings_dictionary_default(s_lookup.chinese), s_lookup.name);
    if (!s_lookup.name[0]) {
        reset_result(LOOKUP_NO_DICTIONARY);
        return;
    }

    s_lookup.page = 0;
    s_lookup.pages = 1;
    s_lookup.pronunciation[0] = 0;
    dictionary_result_t result = dictionary_lookup(s_lookup.name,s_lookup.key,s_lookup.definition);
    s_lookup.state = result == DICTIONARY_FOUND ? LOOKUP_FOUND :
                     result == DICTIONARY_INVALID ? LOOKUP_INVALID : LOOKUP_NOT_FOUND;
    if (result == DICTIONARY_FOUND) {
        if (s_lookup.chinese) dictionary_mark_pinyin(s_lookup.definition,sizeof(s_lookup.definition));
        dictionary_take_pronunciation(s_lookup.definition,s_lookup.chinese,s_lookup.pronunciation);
    }
    dictionary_catalog(source,s_lookup.name,s_lookup.next);
    if (!strcmp(s_lookup.name,s_lookup.next)) s_lookup.next[0] = 0;
}

static void on_enter(app_ctx_t *ctx) {
    (void)ctx;
    memset(&s_lookup,0,sizeof(s_lookup));
    edit_query();
}

static void dictionary_exit(app_ctx_t *ctx) {
    (void)ctx;
    memset(&s_lookup,0,sizeof(s_lookup));
}

static void on_media_lost(app_ctx_t *ctx) {
    (void)ctx;
    s_lookup.media_refresh = false;
    if (s_lookup.query[0]) reset_result(LOOKUP_NO_CARD);
}

static void on_media_ready(app_ctx_t *ctx) {
    (void)ctx;
    s_lookup.media_refresh = s_lookup.query[0] != 0;
}

static app_redraw_t on_tick(app_ctx_t *ctx) {
    if (!s_lookup.media_refresh || s_lookup.editing || ctx->consumed || ctx->pressed ||
        ctx->released || (ctx->touch && ctx->touch->touched)) return APP_REDRAW_NONE;
    s_lookup.media_refresh = false;
    lookup(true);
    return APP_REDRAW_PAGE;
}

static void render_input(uint8_t *fb) {
    ui_text_input_draw(fb,&s_lookup.input,UI_MSG("词典"),
                       UI_MSG("输入中文词语或英文单词、短语"),NULL,UI_MSG("查词"),NULL);
}

static void draw_label(uint8_t *fb, EpdRect box, const char *label, int role, bool right) {
    char text[DICTIONARY_PRONUNCIATION_MAX];
    size_t size = strlen(label);
    memcpy(text,label,size+1);
    int px = ui_text_fit_px(role,text,box.width,box.height-8);
    const char ellipsis[] = "…";
    if (ui_text_fixed_width_px(px,text) > box.width) {
        const int ellipsis_width = ui_text_fixed_width_px(px,ellipsis);
        do {
            do { --size; } while (size && ((unsigned char)text[size]&0xc0)==0x80);
            text[size] = 0;
        } while (size && (size+sizeof(ellipsis)>sizeof(text) ||
                         ui_text_fixed_width_px(px,text)+ellipsis_width>box.width));
        memcpy(text+size,ellipsis,sizeof(ellipsis));
    }
    ui_text_fixed_vc(fb,box.x+(right ? box.width : 0),box.y+box.height/2,px,text,
                     right ? EPD_DRAW_ALIGN_RIGHT : EPD_DRAW_ALIGN_LEFT,false);
}

static void draw_definition(uint8_t *fb) {
    int top = dictionary_box.y+dictionary_box.height+32;
    top += dictionary_pronunciation_layout(fb,(EpdRect){TEXT_LEFT,top-10,TEXT_WIDTH,0},
                                          s_lookup.pronunciation,ui_text_effective_px(UI_TEXT_CAPTION));
    int px = ui_text_effective_px(UI_TEXT_BODY);
    int above = 0, below = 0;
    ttf_measure_line_px(px,"国Agjy",&above,&below);
    int step = px*5/4;
    if (step < above+below+8) step = above+below+8;
    const char *text = s_lookup.definition, *end = text+strlen(text);
    bool font_warning = ttf_font_is_builtin() && !ttf_font_has_text(text);
    int rows = (PAGER_Y-46-top-(font_warning ? 46 : 0))/step;
    if (rows < 1) rows = 1;
    bool english = dictionary_definition_english(text);
    int dash = english ? ttf_text_width_px(px,"-") : 0;
    int lines = 0;
    for (const char *at=text; at<end; ++lines)
        at = dictionary_definition_line(text,at,end,px,TEXT_WIDTH,english,dash).next;
    s_lookup.pages = lines ? (lines+rows-1)/rows : 1;
    if (s_lookup.page >= s_lookup.pages) s_lookup.page = s_lookup.pages-1;
    const char *at = text;
    for (int i=0; i<s_lookup.page*rows; ++i)
        at = dictionary_definition_line(text,at,end,px,TEXT_WIDTH,english,dash).next;
    for (int row=0; row<rows && at<end; ++row) {
        dictionary_definition_line_t line = dictionary_definition_line(text,at,end,px,TEXT_WIDTH,english,dash);
        char line_text[DICTIONARY_TEXT_MAX+1];
        size_t length = (size_t)(line.end-line.start);
        memcpy(line_text,line.start,length);
        if (line.hyphen) line_text[length++] = '-';
        line_text[length] = 0;
        int y = top+step*row+(step+above-below)/2;
        if (english && line.wrapped)
            ttf_draw_text_px_fitted(fb,TEXT_LEFT,y,px,line_text,0,TEXT_WIDTH,true,0,15);
        else
            ttf_draw_text_px(fb,TEXT_LEFT,y,px,line_text,EPD_DRAW_ALIGN_LEFT,0,15);
        at = line.next;
    }
    if (font_warning) {
        const char *hint = UI_MSG("释义有缺字，可安装标准字库");
        ui_text_fixed_vc_gray(fb,UI_LOCK_WIDTH/2,PAGER_Y-65,
                              ui_text_fit_px(UI_TEXT_CAPTION,hint,TEXT_WIDTH,36),hint,
                              EPD_DRAW_ALIGN_CENTER,5,15);
    }
    if (s_lookup.pages > 1)
        ui_nav_draw_page_arrows(fb,PAGER_Y,s_lookup.page,s_lookup.pages,ui_text_effective_px(UI_TEXT_CAPTION));
}

static void render(app_ctx_t *ctx, uint8_t *fb) {
    (void)ctx;
    if (s_lookup.editing) { render_input(fb); return; }
    ui_clear_page(fb);
    ui_nav_status(fb);
    ui_nav_subpage_header(fb,UI_MSG("词典"),ui_text_effective_px(UI_TEXT_TITLE));
    ui_draw_round_rect(fb,query_box,10,UI_GRAY_ITEM_LINE);
    draw_label(fb,(EpdRect){query_box.x+18,query_box.y,query_box.width-72,query_box.height},
               s_lookup.key,UI_TEXT_TITLE,false);
    ui_draw_icon(fb,query_box.x+query_box.width-28,query_box.y+query_box.height/2,28,UI_ICON_PEN_TOOL,UI_GRAY_BLACK);

    if (s_lookup.name[0]) {
        char name[DICTIONARY_NAME_MAX];
        size_t length = strlen(s_lookup.name)-7;
        memcpy(name,s_lookup.name,length);
        name[length] = 0;
        EpdRect label = dictionary_box;
        if (s_lookup.next[0]) {
            label.width -= 34;
            ui_draw_icon(fb,dictionary_box.x+dictionary_box.width-13,dictionary_box.y+dictionary_box.height/2,
                         21,UI_ICON_CHEVRON_RIGHT,UI_GRAY_BLACK);
        }
        draw_label(fb,label,name,UI_TEXT_CAPTION,true);
    }
    ui_hairline(fb,dictionary_box.y+dictionary_box.height-1,TEXT_LEFT,TEXT_WIDTH,UI_GRAY_ITEM_LINE);

    if (s_lookup.state == LOOKUP_FOUND) draw_definition(fb);
    else {
        const char *message = s_lookup.state == LOOKUP_NO_CARD ? UI_MSG("TF 卡尚未挂载") :
            s_lookup.state == LOOKUP_NO_DICTIONARY ? UI_MSG("未安装对应语言的词典") :
            s_lookup.state == LOOKUP_INVALID ? UI_MSG("无法读取此词典") : UI_MSG("未找到释义");
        ui_text_vc(fb,UI_LOCK_WIDTH/2,UI_PAGE_Y(437),UI_TEXT_BODY,message,EPD_DRAW_ALIGN_CENTER,false);
        if (s_lookup.state == LOOKUP_NO_DICTIONARY)
            ui_draw_button(fb,install_box,UI_MSG("安装词典"),false);
    }
    ui_nav_draw(fb,2);
}

static app_redraw_t back(app_ctx_t *ctx) {
    if (s_lookup.editing && s_lookup.state != LOOKUP_EMPTY) {
        s_lookup.editing = false;
        return APP_REDRAW_PAGE;
    }
    ui_nav_request(ctx,2);
    return APP_REDRAW_NONE;
}

static app_redraw_t turn(int direction) {
    int page = s_lookup.page+direction;
    if (s_lookup.state != LOOKUP_FOUND || page < 0 || page >= s_lookup.pages) return APP_REDRAW_NONE;
    s_lookup.page = page;
    return APP_REDRAW_PAGE;
}

static app_redraw_t on_key(app_ctx_t *ctx, int key) {
    if (key == UI_KEY_2) return back(ctx);
    return s_lookup.editing ? APP_REDRAW_NONE : turn(key == UI_KEY_1 ? -1 : 1);
}

static bool tapped(EpdRect rect, const ui_gesture_event_t *ev) {
    return ui_rect_hit(rect,ev->x0,ev->y0) && ui_rect_hit(rect,ev->x,ev->y);
}

static app_redraw_t on_gesture(app_ctx_t *ctx, const ui_gesture_event_t *ev) {
    if (s_lookup.editing) {
        ui_input_result_t result = ui_text_input_gesture(&s_lookup.input,ev);
        if (result == UI_INPUT_CANCEL) return back(ctx);
        if (result == UI_INPUT_DONE) {
            char key[DICTIONARY_WORD_MAX];
            bool chinese;
            if (dictionary_query_key(s_lookup.draft,key,&chinese)) {
                strcpy(s_lookup.key,key);
                strcpy(s_lookup.query,s_lookup.draft);
                s_lookup.chinese = chinese;
                s_lookup.editing = false;
                lookup(true);
                return APP_REDRAW_PAGE;
            }
            ui_snprintf(s_lookup.input.notice,sizeof(s_lookup.input.notice),UI_MSG("请输入要查询的词语"));
        }
        if (result == UI_INPUT_NONE) return APP_REDRAW_NONE;
        render_input(ctx->fb);
        return APP_REDRAW_AREA;
    }
    if (ev->type != UI_GESTURE_TAP) return APP_REDRAW_NONE;
    if (ui_nav_subpage_close_hit(ev)) return back(ctx);
    if (tapped(query_box,ev)) { edit_query(); return APP_REDRAW_PAGE; }
    if (s_lookup.next[0] && tapped(dictionary_box,ev)) {
        strcpy(s_lookup.name,s_lookup.next);
        lookup(false);
        return APP_REDRAW_PAGE;
    }
    if (s_lookup.state == LOOKUP_NO_DICTIONARY && tapped(install_box,ev)) {
        ui_dictionary_catalog_open();
        ui_nav_request(ctx,3);
        return APP_REDRAW_NONE;
    }
    for (int direction=-1; direction<=1; direction+=2)
        if (tapped(ui_nav_page_arrow_rect(direction,PAGER_Y),ev)) return turn(direction);
    int tab = ui_nav_hit(ev->x0,ev->y0);
    if (tab >= 0 && tab == ui_nav_hit(ev->x,ev->y)) ui_nav_request(ctx,tab);
    return APP_REDRAW_NONE;
}

static EpdRect area_hint(app_ctx_t *ctx) { (void)ctx; return ui_text_input_area(); }
static bool no_menu(app_ctx_t *ctx) { (void)ctx; return false; }

const app_desc_t app_dictionary = {
    .title=UI_MSG("词典"), .detail=UI_MSG("离线词典"), .defer_middle_short=true,
    .menu_handle_enabled=no_menu, .on_enter=on_enter, .on_exit=dictionary_exit,
    .on_media_lost=on_media_lost, .on_media_ready=on_media_ready, .render=render,
    .on_gesture=on_gesture, .on_key=on_key, .on_tick=on_tick, .area_hint=area_hint,
};
