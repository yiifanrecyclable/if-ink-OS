/* SPDX-License-Identifier: Apache-2.0
 * 阅读控制层的纯绘制与共同几何；仅由app_book.c包含。/ Pure reader-control drawing and shared geometry, private to app_book.c.
 */
#pragma once
static char s_reader_face_label[96];
#define READER_FONT_NAME_PX 40
static int reader_px(int role){return (role*app_settings_system_font_size()+50)/100;}
static int reader_font_name_px(void) {
    return reader_px(READER_FONT_NAME_PX);
}
static int reader_font_row_height(void) {
    return reader_font_name_px() + 24;
}

enum {
    READER_LAYOUT_MODES_HEIGHT = 128,
    READER_LAYOUT_MODES_TOP = 1084 - READER_LAYOUT_MODES_HEIGHT,
};

static int reader_binding_count(void) {
    return book_kind() == BOOK_KIND_MARKDOWN ? READER_ACTION_ORIENTATION : READER_ACTION_COUNT;
}

static reader_action_t reader_effective_action(unsigned slot) {
    reader_action_t action = reader_input_action(slot);
    return (int)action < reader_binding_count() ? action : READER_ACTION_NONE;
}

static const char *reader_shortcut_display_value(unsigned slot) {
    return slot == READER_HOLD ? reader_shortcut_value(slot) : reader_action_name(reader_effective_action(slot));
}

static int reader_row_height(void) {
    if (s_reader_panel == READER_PANEL_SHORTCUTS) return 790 / READER_SHORTCUT_COUNT;
    if (s_reader_panel == READER_PANEL_BINDING) return 790 / reader_binding_count();
    int text_height = reader_px(UI_TEXT_BODY);
    if (s_reader_panel == READER_PANEL_FONT_PICKER) return reader_font_row_height();
    if (s_reader_panel == READER_PANEL_LAYOUT_SETTINGS) {
        int height = 88 + text_height * 3 / 4;
        const int limit = (READER_LAYOUT_MODES_TOP - UI_PAGE_Y(220) - 12) / 6;
        if (book_kind() != BOOK_KIND_MARKDOWN && height > limit) height = limit;
        return height;
    }
    int height = text_height * 2 + 48;
    return height < 112 ? 112 : height;
}

static int reader_layout_rows(void) { return book_kind() == BOOK_KIND_MARKDOWN ? 6 : 7; }

static int reader_control_rows(void) {
    if (s_reader_panel == READER_PANEL_LAYOUT_SETTINGS) return reader_layout_rows();
    if (s_reader_panel == READER_PANEL_SHORTCUTS) return READER_SHORTCUT_COUNT;
    if (s_reader_panel == READER_PANEL_BINDING) return reader_binding_count();
    int count = (1010 - UI_PAGE_Y(220)) / reader_row_height();
    return count < 1 ? 1 : count;
}

static EpdRect reader_control_row(int visible) {
    int height = reader_row_height();
    if (s_reader_panel == READER_PANEL_LAYOUT_SETTINGS && visible == 6)
        return (EpdRect){36, READER_LAYOUT_MODES_TOP, 612, READER_LAYOUT_MODES_HEIGHT};
    return (EpdRect){36, UI_PAGE_Y(220) + visible * height, 612, height};
}

static int reader_control_row_at(int y) {
    int rows = reader_control_rows();
    for (int row = 0; row < rows; ++row) {
        EpdRect r = reader_control_row(row);
        if (y >= r.y && y < r.y + r.height) return row;
    }
    return -1;
}

static EpdRect reader_layout_mode_rect(EpdRect grid, int row, int column) {
    int left = grid.width * column / 3;
    int right = grid.width * (column + 1) / 3;
    int top = grid.height * row / 2;
    int bottom = grid.height * (row + 1) / 2;
    return (EpdRect){grid.x + left, grid.y + top, right - left, bottom - top};
}
static unsigned s_reader_names_shown;
static bool s_reader_names_settled;
static const char *reader_font_label(void) {
    if (s_reader_language == CONTENT_LANGUAGE_VIETNAMESE) return UI_MSG("越南语阅读字体");
    return s_reader_english ? UI_MSG("英文阅读字体") : UI_MSG("阅读字体");
}
static uint8_t reader_font_coverage(void) {
    if (s_reader_language == CONTENT_LANGUAGE_VIETNAMESE) return TTF_COVERAGE_VIETNAMESE;
    return (s_reader_english && !s_reader_localized_cover) ? TTF_COVERAGE_LATIN : TTF_COVERAGE_CHINESE;
}
static const ttf_font_item_t *reader_font_item(int index) {
    return ttf_font_picker_item(index, reader_font_coverage());
}
static const char *reader_empty_font_list(void) {
    return ttf_font_picker_pending() ? UI_MSG("正在检查字体…") : UI_MSG("TF 卡没有可选字体");
}
static void reader_set_control_page(int page) {
    if (s_reader_panel == READER_PANEL_FONT_PICKER) ttf_name_preview_pause();
    s_control_page = page;
}
static EpdRect reader_font_name_rect(int row, bool selected) {
    EpdRect r = reader_control_row(row);
    int badge = selected ? ui_text_fixed_width_px(reader_px(UI_TEXT_CAPTION), UI_MSG("已选择")) + 24 : 0;
    return (EpdRect){r.x + 12, r.y, r.width - 24 - badge, r.height - 1};
}
static app_redraw_t reader_font_preview_tick(app_ctx_t *ctx) {
    if (s_reader_names_settled ||
        !ttf_name_preview_idle(ctx->now_ms,ctx->consumed||ctx->pressed||ctx->released||
                               (ctx->touch&&ctx->touch->touched))) return APP_REDRAW_NONE;
    int rows = reader_control_rows(), first = s_control_page * rows, px = reader_font_name_px();
    for (int row = 0; row < rows; ++row) {
        const ttf_font_item_t *item = reader_font_item(first+row);
        if (!item) continue;
        EpdRect area = reader_font_name_rect(row,!strcmp(s_font_path,item->path));
        if (!ttf_name_preview_request(item,ttf_font_localized_name(item->name),px,area.width))
            return APP_REDRAW_NONE;
    }
    s_reader_names_settled = true;
    EpdRect dirty = {0};
    for (int row = 0; row < rows; ++row) {
        const ttf_font_item_t *item = reader_font_item(first+row);
        if (!item || (s_reader_names_shown & (1u << row))) continue;
        EpdRect area = reader_font_name_rect(row,!strcmp(s_font_path,item->path));
        if (ttf_name_preview_draw(ctx->fb,item,ttf_font_localized_name(item->name),px,area,UI_GRAY_WHITE,true)) {
            s_reader_names_shown |= 1u << row;
            dirty = ui_rect_union(dirty,area);
        }
    }
    if (!dirty.width) return APP_REDRAW_NONE;
    s_area = dirty;
    s_mode = MODE_GL16;
    return APP_REDRAW_AREA;
}
static int reader_control_top(void){int h=reader_px(UI_TEXT_TITLE)+reader_px(UI_TEXT_BODY)*2+reader_px(UI_TEXT_CAPTION)*2+168;return 1096-h;}
static int reader_progress_y(void){return reader_control_top()+reader_px(UI_TEXT_TITLE)+reader_px(UI_TEXT_CAPTION)+70;}
static int reader_actions_y(void){return reader_progress_y()+reader_px(UI_TEXT_CAPTION)+48;}
static int reader_actions_height(void){return reader_px(UI_TEXT_BODY)*2+16;}
static EpdRect reader_jump_back_rect(void){int width=reader_px(UI_TEXT_CAPTION)*5+24;return (EpdRect){668-width,reader_progress_y()+16,width,reader_actions_y()-reader_progress_y()-16};}
static int reader_progress_from_x(int x){int p=(x-36)*100/612;return p<0?0:p>100?100:p;}
static int reader_binding_owner(int action){for(int i=0;action&&i<READER_SHORTCUT_COUNT;++i)if(reader_input_action(i)==action)return i;return -1;}
static int reader_panel_tab(void){
    if(s_reader_panel==READER_PANEL_BOOKMARKS)return 1;
    if(s_reader_panel==READER_PANEL_FONT_SETTINGS||s_reader_panel==READER_PANEL_FONT_PICKER||s_reader_panel==READER_PANEL_MARKDOWN_SIZES)return 2;
    if(s_reader_panel==READER_PANEL_LAYOUT_SETTINGS||s_reader_panel==READER_PANEL_RULE_SETTINGS)return 3;
    return s_reader_panel==READER_PANEL_TOOLS?-1:4;
}
static void reader_control_text(uint8_t *fb,int x,int y,int role,const char *text,int align,bool inverse){ui_text_fixed_vc(fb,x,y,reader_px(role),text,align,inverse);}
static const char *reader_exit_subject(void) {
    if (book_kind() != BOOK_KIND_MARKDOWN) return UI_MSG("书籍");
    return ui_i18n_english() ? "doc" : UI_MSG("文档");
}
static void reader_control_label(uint8_t *fb,EpdRect r,const char *text,const char *value){
    epd_fill_rect((EpdRect){r.x,r.y+r.height-1,r.width,1},UI_GRAY_ITEM_LINE,fb);
    char label[192];copy_text(label,sizeof(label),text);int width=value&&*value?320:570;
    fit_fixed_text(label,reader_px(UI_TEXT_BODY),width);
    reader_control_text(fb,r.x+12,r.y+r.height/2,UI_TEXT_BODY,label,EPD_DRAW_ALIGN_LEFT,false);
    if(value&&*value){char detail[128];copy_text(detail,sizeof(detail),value);fit_fixed_text(detail,reader_px(UI_TEXT_CAPTION),238);reader_control_text(fb,r.x+r.width-12,r.y+r.height/2,UI_TEXT_CAPTION,detail,EPD_DRAW_ALIGN_RIGHT,false);}
}
static bool reader_layout_mode_enabled(int row, int column) {
    if (row == 1 && column == 0 && (s_reader_english || s_reader_language == CONTENT_LANGUAGE_VIETNAMESE)) return false;
    return row == 0 || column != 2 || reader_landscape();
}
static void draw_reader_layout_modes(uint8_t *fb, EpdRect grid) {
    const char *labels[2][3] = {
        {UI_MSG("横排"), UI_MSG("竖屏"), UI_MSG("单栏")},
        {UI_MSG("竖排"), UI_MSG("横屏"), UI_MSG("双栏")},
    };
    const bool lower_selected[] = {
        reader_book_vertical(), reader_landscape(), s_reader_screen == APP_BOOK_LANDSCAPE_TWO_COLUMNS,
    };
    for (int column = 1; column < 3; ++column) {
        int x = reader_layout_mode_rect(grid, 0, column).x;
        epd_fill_rect((EpdRect){x, grid.y, 1, grid.height}, UI_GRAY_ITEM_LINE, fb);
    }
    for (int row = 0; row < 2; ++row) {
        for (int column = 0; column < 3; ++column) {
            EpdRect cell = reader_layout_mode_rect(grid, row, column);
            int px = reader_px(UI_TEXT_BODY);
            const char *label = labels[row][column];
            while (px > 16 && ui_text_fixed_width_px(px, label) > cell.width - 16) --px;
            bool selected = lower_selected[column] == (row == 1);
            uint8_t ink = selected ? UI_INK_BLACK : reader_layout_mode_enabled(row, column) ? 8 : 10;
            ui_text_fixed_vc_gray(fb, cell.x + cell.width / 2, cell.y + cell.height / 2,
                                  px, label, EPD_DRAW_ALIGN_CENTER, ink, UI_INK_WHITE);
        }
    }
}
static void reader_control_footer(uint8_t *fb){
    static const char *const labels[]={UI_MSG("目录"),UI_MSG("书签"),UI_MSG("文字"),UI_MSG("版式"),UI_MSG("更多")};
    static const ui_icon_t icons[]={UI_ICON_LIST,UI_ICON_BOOKMARK,UI_ICON_TYPE,UI_ICON_SLIDERS_HORIZONTAL,UI_ICON_SETTINGS};
    int selected=s_view==TOC?0:reader_panel_tab();
    int label_px=reader_px(UI_TEXT_BODY);
    // 英文入口共用最小适配字号，避免长短标签视觉大小不一。/ Share the smallest fitting English size across all footer labels.
    if(ui_i18n_english())for(int i=0;i<5;++i){
        int fit=ui_text_fit_px(UI_TEXT_BODY,labels[i],tool_rect(i).width-12,48);
        if(fit<label_px)label_px=fit;
    }
    epd_fill_rect((EpdRect){0,1096,684,120},UI_GRAY_WHITE,fb);ui_hairline(fb,1096,0,684,UI_GRAY_SECTION_LINE);
    for(int i=0;i<5;++i){EpdRect r=tool_rect(i);bool on=i==selected;
        if(on)epd_fill_rect((EpdRect){r.x+r.width/2-22,1104,44,5},0x44,fb);
        ui_draw_icon(fb,r.x+r.width/2,1131,36,icons[i],UI_GRAY_BLACK);
        ui_text_fixed_vc(fb,r.x+r.width/2,1183,label_px,labels[i],EPD_DRAW_ALIGN_CENTER,false);
    }
}
static void reader_status(uint8_t *fb, const char *title, bool landscape) {
    bool restore_reading = app_font_reading_active();
    char face[TTF_FONT_PATH_MAX];
    if (restore_reading) {
        copy_text(face,sizeof(face),ttf_font_path());
        app_font_activate_system();
    }
    ui_nav_reader_status(fb,title,landscape);
    if (landscape && s_reader_notice[0] && s_reader_panel == READER_PANEL_NONE) {
        char notice[sizeof(s_reader_notice)];
        copy_text(notice,sizeof(notice),s_reader_notice);
        fit_fixed_text(notice,UI_STATUS_SIGNATURE_PX,376);
        epd_fill_rect((EpdRect){UI_LOCK_HEIGHT/2-200,8,400,40},UI_GRAY_WHITE,fb);
        ui_text_fixed_vc(fb,UI_LOCK_HEIGHT/2,UI_STATUS_CENTER_Y,UI_STATUS_SIGNATURE_PX,
                         notice,EPD_DRAW_ALIGN_CENTER,false);
    }
    if (restore_reading) app_font_restore_reading(face);
}
static void reader_page_status(uint8_t *fb) {
    char title[144];
    reader_header_title(title,sizeof(title));
    reader_status(fb,title,false);
}

static void reader_control_header(uint8_t *fb,const char *title){
    EpdRect close = reader_portrait_close_rect();
    ui_nav_subpage_frame(fb);
    reader_control_text(fb, UI_LOCK_WIDTH / 2, close.y + close.height / 2,
                        UI_TEXT_TITLE, title, EPD_DRAW_ALIGN_CENTER, false);
}
static void reader_control_pager(uint8_t *fb,int count,int page){
    int pages=count?1+(count-1)/reader_control_rows():1;
    if(pages<=1)return;
    ui_nav_draw_page_arrows(fb,1050,page,pages,reader_px(UI_TEXT_CAPTION));
}
static int reader_control_count(void){
    switch(s_reader_panel){
    case READER_PANEL_FONT_PICKER:return ttf_font_picker_count(reader_font_coverage());
    case READER_PANEL_BOOKMARKS:return (int)bookmark_count()+2;
    case READER_PANEL_LAYOUT_SETTINGS:return reader_layout_rows();
    case READER_PANEL_SHORTCUTS:return READER_SHORTCUT_COUNT;
    case READER_PANEL_BINDING:return reader_binding_count();
    case READER_PANEL_REFRESH_SETTINGS:return 6;
    case READER_PANEL_RULE_SETTINGS:return 5;
    default:return 0;
    }
}
static void draw_pill_slider(uint8_t *fb,EpdRect r,const char *left,const char *right,const char *value,int index,int count,int lp,int rp){
    (void)left;(void)right;(void)lp;(void)rp;
    int cy=r.y+r.height/2,x0=r.x+64,x1=r.x+r.width-64;
    reader_control_text(fb,r.x+24,cy,UI_TEXT_TITLE,"−",EPD_DRAW_ALIGN_CENTER,false);
    reader_control_text(fb,r.x+r.width-24,cy,UI_TEXT_TITLE,"+",EPD_DRAW_ALIGN_CENTER,false);
    epd_fill_rect((EpdRect){x0,cy-2,x1-x0,4},0xbb,fb);
    int cx=count>1?x0+(x1-x0)*index/(count-1):x0;
    epd_fill_rect((EpdRect){x0,cy-2,cx-x0,4},0x44,fb);epd_fill_circle(cx,cy,9,0x44,fb);
    reader_control_text(fb,r.x+r.width-75,r.y-22,UI_TEXT_CAPTION,value,EPD_DRAW_ALIGN_RIGHT,false);
}
static void reader_control_slider(uint8_t *fb,int slider,const char *label,const char *value,int index,int count){
    EpdRect r=reader_slider_rect(slider);if(r.width<=0)return;
    reader_control_text(fb,48,r.y-22,UI_TEXT_BODY,label,EPD_DRAW_ALIGN_LEFT,false);
    draw_pill_slider(fb,r,"","",value,index,count,0,0);
    ui_hairline(fb,r.y+r.height+8,36,612,UI_GRAY_ITEM_LINE);
}
static void reader_progress_status(char *text,size_t cap,unsigned progress){
    if(s_progress_drag){
        ui_snprintf(text,cap,UI_MSG("松手跳转至 %u%%"),progress);
    }else if(book_kind()==BOOK_KIND_EPUB){
        char pages[40],title[128];
        ui_snprintf(pages,sizeof(pages),UI_MSG("第 %u/%u 页"),(unsigned)s_page+1,(unsigned)book_layout_page_count());
        reader_footer_chapter_name(title,sizeof(title));
        ui_snprintf(text,cap,"%s%s%s",pages,title[0]?" · ":"",title);
    }else{
        ui_snprintf(text,cap,UI_MSG("本章 %u/%u 页 · %u/%u 节"),(unsigned)s_page+1,
                    (unsigned)book_layout_page_count(),(unsigned)s_chapter+1,(unsigned)book_chapter_count());
    }
}

static void reader_control_progress(uint8_t *fb){
    int caption=reader_px(UI_TEXT_CAPTION);unsigned progress=s_progress_drag?(unsigned)s_progress_percent:percent(s_page);
    int y=reader_progress_y(),thumb=36+612*(int)progress/100;
    epd_fill_rect((EpdRect){36,y-3,612,6},0xcc,fb);epd_fill_rect((EpdRect){36,y-3,thumb-36,6},0x44,fb);epd_fill_circle(thumb,y,12,0x44,fb);
    char page[176];reader_progress_status(page,sizeof(page),progress);
    int page_width=612-(s_jump_back_valid?reader_jump_back_rect().width:0);
    fit_fixed_text(page,caption,page_width);
    reader_control_text(fb,36,y+caption/2+20,UI_TEXT_CAPTION,page,EPD_DRAW_ALIGN_LEFT,false);
    if(s_jump_back_valid)reader_control_text(fb,648,y+caption/2+20,UI_TEXT_CAPTION,UI_MSG("返回跳转前"),EPD_DRAW_ALIGN_RIGHT,false);
}
static void draw_reader_tools(uint8_t *fb){
    int top=reader_control_top(),title=reader_px(UI_TEXT_TITLE),caption=reader_px(UI_TEXT_CAPTION);
    for(int d=0;d<UI_NAV_SHADOW_DEPTH;++d)epd_fill_rect((EpdRect){0,top-UI_NAV_SHADOW_DEPTH+d,684,1},(uint8_t)(0xff-(d+1)*0x66/UI_NAV_SHADOW_DEPTH),fb);
    epd_fill_rect((EpdRect){0,top,684,1096-top},UI_GRAY_WHITE,fb);
    ui_hairline(fb,top,0,684,UI_GRAY_SECTION_LINE);
    int values_y=top+28+title/2;
    unsigned progress=s_progress_drag?(unsigned)s_progress_percent:percent(s_page);
    char values[3][40];ui_snprintf(values[0],40,"%u%%",progress);ui_snprintf(values[1],40,UI_MSG("%lu 分钟"),(unsigned long)(s_session_read_ms/60000));ui_snprintf(values[2],40,UI_MSG("%lu 次"),(unsigned long)s_session_turns);
    const char *labels[]={UI_MSG("阅读进度"),UI_MSG("本次阅读"),UI_MSG("翻页")};
    for(int i=0;i<3;++i){int cx=114+i*228;reader_control_text(fb,cx,values_y,UI_TEXT_TITLE,values[i],EPD_DRAW_ALIGN_CENTER,false);reader_control_text(fb,cx,values_y+title/2+caption/2+14,UI_TEXT_CAPTION,labels[i],EPD_DRAW_ALIGN_CENTER,false);}
    reader_control_progress(fb);
    int ay=reader_actions_y(),h=reader_actions_height(),body=reader_px(UI_TEXT_BODY);
    const char *first[]={UI_MSG("退出"),!s_reader_fullscreen?UI_MSG("常规"):s_reader_immersive?UI_MSG("沉浸"):UI_MSG("普通"),bookmark_is_current()?UI_MSG("取消"):UI_MSG("添加"),UI_MSG("阅读")};
    const char *second[]={reader_exit_subject(),!s_reader_fullscreen?UI_MSG("布局"):UI_MSG("全屏"),UI_MSG("书签"),UI_MSG("摘录")};
    if(ui_i18n_english()){first[2]=bookmark_is_current()?"Remove":"Add";second[2]="bookmark";}
    int above=0,below=0;ui_text_fixed_measure_px(body,UI_MSG("退出全屏阅读书签列表摘录"),&above,&below);int text_step=(body+6+above+below+1)/2;
    bool excerpt_document = book_excerpt_path(s_path);
    for (int i=0;i<4;++i) {
        int cx=(2*i+1)*684/8;
        if (i) epd_fill_rect((EpdRect){i*684/4,ay+12,1,h-24},UI_GRAY_ITEM_LINE,fb);
        uint8_t ink = i == 3 && excerpt_document ? 9 : UI_INK_BLACK;
        ui_text_fixed_vc_gray(fb,cx,ay+h/2-text_step/2,body,first[i],EPD_DRAW_ALIGN_CENTER,ink,UI_INK_WHITE);
        ui_text_fixed_vc_gray(fb,cx,ay+h/2+(text_step+1)/2,body,second[i],EPD_DRAW_ALIGN_CENTER,ink,UI_INK_WHITE);
    }
}
// 标签白描边，淡化底图保持真实阅读区域可见。/ White halos keep labels legible over the faded reading page.
static void reader_help_label_aligned(uint8_t *fb,int x,int y,int px,const char *text,int align){
    for(int dx=-3;dx<=3;dx+=3)for(int dy=-3;dy<=3;dy+=3)ui_text_fixed_vc_gray(fb,x+dx,y+dy,px,text,align,UI_INK_WHITE,UI_INK_WHITE);
    ui_text_fixed_vc_gray(fb,x,y,px,text,align,UI_INK_BLACK,UI_INK_WHITE);
}
static void reader_help_label(uint8_t *fb,int x,int y,int px,const char *text){reader_help_label_aligned(fb,x,y,px,text,EPD_DRAW_ALIGN_CENTER);}
// 操作、缩略图和示例共用相同分区比例。/ Actions, thumbnails and guidance share one region model.
static EpdRect reader_tap_rect(EpdRect area,reader_tap_layout_t layout,unsigned zone){
    reader_tap_region_t r=reader_input_tap_region(layout,zone,area.width,area.height);
    return (EpdRect){area.x+r.x,area.y+r.y,r.width,r.height};
}
static EpdRect reader_basic_option(int index){return (EpdRect){36+324*index,238,288,652};}
static void draw_reader_basic(uint8_t *fb){
    static const char *const titles[]={UI_MSG("左／中／右"),UI_MSG("上／中／下")};
    static const char *const labels[]={UI_MSG("上一页"),UI_MSG("面板"),UI_MSG("下一页")};
    for(int mode=0;mode<2;++mode){EpdRect card=reader_basic_option(mode),paper={card.x+8,320,card.width-16,450};
        reader_control_text(fb,card.x+card.width/2,268,UI_TEXT_BODY,titles[mode],EPD_DRAW_ALIGN_CENTER,false);
        for(int z=0;z<3;++z){
            EpdRect r=reader_tap_rect(paper,(reader_tap_layout_t)mode,z);
            epd_draw_rect(r,0x88,fb);
            int px=ui_text_fit_px(UI_TEXT_CAPTION,labels[z],r.width-8,40);
            ui_text_fixed_vc_gray(fb,r.x+r.width/2,r.y+r.height/2,px,labels[z],EPD_DRAW_ALIGN_CENTER,0,15);}
        bool selected=reader_input_tap_layout()==mode;
        // 外框与示意图之间保留白隙，选中状态不依赖说明文字。/ Leave a white gap between the selection frame and the diagram; no selection caption is needed.
        if(selected)for(int inset=0;inset<3;++inset)epd_draw_rect((EpdRect){paper.x-8+inset,paper.y-8+inset,paper.width+16-2*inset,paper.height+16-2*inset},0x44,fb);
    }
    reader_control_text(fb,342,1020,UI_TEXT_CAPTION,UI_MSG("图书与文档共用，实体按键不变"),EPD_DRAW_ALIGN_CENTER,false);
}
    // 朱自清《荷塘月色》开篇，公有领域；出处见阅读操作说明。/ Public-domain opening by Zhu Ziqing; source in reader documentation.
static const char *const reader_help_paragraphs[]={
        "这几天心里颇不宁静。今晚在院子里坐着乘凉，忽然想起日日走过的荷塘，在这满月的光里，总该另有一番样子吧。月亮渐渐地升高了，墙外马路上孩子们的欢笑，已经听不见了；妻在屋里拍着闰儿，迷迷糊糊地哼着眠歌。我悄悄地披了大衫，带上门出去。",
        "沿着荷塘，是一条曲折的小煤屑路。这是一条幽僻的路；白天也少人走，夜晚更加寂寞。荷塘四面，长着许多树，蓊蓊郁郁的。路的一旁，是些杨柳，和一些不知道名字的树。没有月光的晚上，这路上阴森森的，有些怕人。今晚却很好，虽然月光也还是淡淡的。",
        "路上只我一个人，背着手踱着。这一片天地好像是我的；我也像超出了平常的自己，到了另一世界里。我爱热闹，也爱冷静；爱群居，也爱独处。像今晚上，一个人在这苍茫的月下，什么都可以想，什么都可以不想，便觉是个自由的人。白天里一定要做的事，一定要说的话，现在都可不理。这是独处的妙处，我且受用这无边的荷香月色好了。"};
static int reader_help_footer_center(void) {
    return reader_landscape() ? UI_LOCK_WIDTH - 46 : UI_BAR_TOP + READER_REGULAR_FOOTER_INSET + 22;
}
static EpdRect reader_help_exit_rect(int center_y) { return (EpdRect){24,center_y-26,64,52}; }
static EpdRect reader_help_toggle_rect(int center_y) { return (EpdRect){96,center_y-26,460,52}; }
static void reader_help_controls(uint8_t *fb, int center_y) {
    EpdRect exit=reader_help_exit_rect(center_y), toggle=reader_help_toggle_rect(center_y);
    int width=epd_rotated_display_width();
    epd_fill_rect((EpdRect){0,exit.y,width,epd_rotated_display_height()-exit.y},UI_GRAY_WHITE,fb);
    ui_hairline(fb,exit.y,0,width,UI_GRAY_SECTION_LINE);
    ui_nav_close_in(fb,exit);
    epd_draw_rect((EpdRect){toggle.x+8,center_y-14,28,28},UI_GRAY_BLACK,fb);
    if(!s_help_hide)epd_fill_rect((EpdRect){toggle.x+14,center_y-8,16,16},UI_GRAY_BLACK,fb);
    const char *label=UI_MSG("在每本书开始时显示");
    int px=ui_text_fit_px(UI_TEXT_BODY,label,toggle.width-54,reader_px(UI_TEXT_BODY));
    ui_text_fixed_vc(fb,toggle.x+48,center_y,px,label,EPD_DRAW_ALIGN_LEFT,false);
}
static void draw_reader_help(uint8_t *fb){
    epd_fill_rect((EpdRect){0,UI_STATUS_HEIGHT,684,1216-UI_STATUS_HEIGHT},UI_GRAY_WHITE,fb);
    // 按实际字体量宽换行，底图跨越三个点击区；不修改当前书籍的分页状态。/ Measure the active face across all tap zones without changing book pagination.
    const int footer_center=reader_help_footer_center();
    const int footer_top=reader_help_exit_rect(footer_center).y;
    const int text_bottom=footer_top-24;
    int text_y=196;
    for(unsigned i=0;i<sizeof(reader_help_paragraphs)/sizeof(reader_help_paragraphs[0])&&text_y<text_bottom;++i){
        const char *at=reader_help_paragraphs[i];bool first=true;
        while(*at&&text_y<text_bottom){
            char line[256]="";size_t used=0;
            if(first){copy_text(line,sizeof(line),"　　");used=strlen(line);first=false;}
            while(*at){
                const char *next=at+1;while((*next&0xc0)==0x80)++next;
                size_t bytes=(size_t)(next-at);if(used+bytes>=sizeof(line))break;
                memcpy(line+used,at,bytes);line[used+bytes]=0;
                if(ui_text_fixed_width_px(42,line)>612){line[used]=0;break;}
                used+=bytes;at=next;
            }
            ui_text_fixed_vc_gray(fb,36,text_y,42,line,EPD_DRAW_ALIGN_LEFT,12,15);text_y+=47;
        }
        text_y+=10;
    }
    EpdRect area=reader_area();
    const char *labels[]={UI_MSG("上一页"),UI_MSG("打开面板"),UI_MSG("下一页")};
    reader_tap_layout_t layout=reader_input_tap_layout();
    for(int i=0;i<3;++i){EpdRect r=reader_tap_rect(area,layout,(unsigned)i);int top=r.y,end=r.y+r.height;if(end>footer_top)end=footer_top;
        if(i){if(layout==READER_TAP_ROWS)epd_fill_rect((EpdRect){0,r.y,684,2},UI_GRAY_BLACK,fb);else epd_fill_rect((EpdRect){r.x,top,2,end-top},UI_GRAY_BLACK,fb);}
        int x=r.x+r.width/2,cy=(top+end)/2;reader_help_label(fb,x,cy-25,36,UI_MSG("单击"));reader_help_label(fb,x,cy+25,36,labels[i]);}
    ui_hairline(fb,area.y,0,UI_LOCK_WIDTH,UI_GRAY_SECTION_LINE);
    // 箭头向下指向实体键并避开装配遮挡区。/ Arrows point to the physical keys above the bezel occlusion zone.
    const char *keys[]={UI_MSG("上一页"),UI_MSG("短按：面板"),UI_MSG("下一页")};
    for(int i=0;i<3;++i){
        int x=114+i*228;reader_help_label(fb,x,1015,36,keys[i]);if(i==1)reader_help_label(fb,x,1055,36,UI_MSG("长按：首页"));
        for(int y=i==1?1081:1045;y<1096;y+=12)epd_fill_rect((EpdRect){x,y,2,7},UI_GRAY_BLACK,fb);
        for(int d=0;d<2;++d){epd_draw_line(x-7+d,1091,x+d,1101,UI_GRAY_BLACK,fb);epd_draw_line(x+7+d,1091,x+d,1101,UI_GRAY_BLACK,fb);}
    }
    reader_help_controls(fb,footer_center);
}
static EpdRect reader_rule_offset_rect(int direction){EpdRect row=reader_control_row(3-s_control_page*reader_control_rows());return (EpdRect){direction<0?332:540,row.y+12,96,row.height-24};}
static void reader_rule_offset(uint8_t *fb,EpdRect r){
    ui_hairline(fb,r.y+r.height-1,r.x,r.width,UI_GRAY_ITEM_LINE);
    reader_control_text(fb,48,r.y+r.height/2,UI_TEXT_BODY,UI_MSG("上下位置"),EPD_DRAW_ALIGN_LEFT,false);
    for(int dir=-1;dir<=1;dir+=2){EpdRect b=reader_rule_offset_rect(dir);epd_draw_rect(b,UI_GRAY_ITEM_LINE,fb);reader_control_text(fb,b.x+b.width/2,b.y+b.height/2,UI_TEXT_TITLE,dir<0?"−":"+",EPD_DRAW_ALIGN_CENTER,false);}
    char value[24];ui_snprintf(value,sizeof(value),"%+d px",reader_layout().rule_offset);reader_control_text(fb,484,r.y+r.height/2,UI_TEXT_CAPTION,value,EPD_DRAW_ALIGN_CENTER,false);
}
static void reader_rule_preview(uint8_t *fb,EpdRect r,int style){
    bool selected=(int)reader_layout().rule==style;
    const char *names[]={UI_MSG("无"),UI_MSG("虚线"),UI_MSG("点线")};
    reader_control_label(fb,r,names[style],selected?UI_MSG("已选择"):"");
    int x=166,y=r.y+r.height/2,w=280;
    ui_text_fixed_vc_gray(fb,x,y-12,reader_px(UI_TEXT_CAPTION),UI_MSG("阅读文字 Aa"),EPD_DRAW_ALIGN_LEFT,7,15);
    if(style){int dash=style==1?19:2,period=style==1?31:13;for(int dx=0;dx<w;dx+=period)epd_fill_rect((EpdRect){x+dx,y+18,dx+dash>w?w-dx:dash,2},0x50,fb);}
}
static EpdRect reader_markdown_font_row(void){return (EpdRect){36,174,612,70};}
static EpdRect reader_excerpt_weight_row(void){return (EpdRect){36,244,612,54};}
typedef enum { TYPE_FONT, TYPE_WEIGHT, TYPE_SIZE, TYPE_HYPHEN, TYPE_PREVIEW } reader_type_section_t;

static bool reader_typography_panel(void) {
    return s_reader_panel == READER_PANEL_FONT_SETTINGS && !book_excerpt_path(s_path);
}

static EpdRect reader_type_section(bool wide, reader_type_section_t section) {
    static const int portrait_book[] = {164,246,328,508,590,1096};
    static const int portrait_doc[] = {164,246,328,712,794,1096};
    static const int landscape[] = {72,144,216,354,426,684};
    const int *edges = wide ? landscape : reader_markdown_font_panel() ? portrait_doc : portrait_book;
    return (EpdRect){wide ? 24 : 36,edges[section],wide ? WIDE_PANE_WIDTH-48 : 612,
                     edges[section+1]-edges[section]};
}

enum { READER_WEIGHT_WIDTH = 126, READER_WEIGHT_GAP = 10 };
static const unsigned reader_weight_order[] = {CONTENT_WEIGHT_LIGHT,CONTENT_WEIGHT_ORIGINAL,CONTENT_WEIGHT_HEAVY};
static EpdRect reader_weight_button(EpdRect row, int i) {
    int first = row.x+row.width-12-3*READER_WEIGHT_WIDTH-2*READER_WEIGHT_GAP;
    return (EpdRect){first+i*(READER_WEIGHT_WIDTH+READER_WEIGHT_GAP),row.y+(row.height-44)/2,
                     READER_WEIGHT_WIDTH,44};
}

static int reader_weight_hit(EpdRect row, int x, int y) {
    for (int i=0; i<3; ++i)
        if (ui_rect_hit(reader_weight_button(row,i),x,y)) return (int)reader_weight_order[i];
    return -1;
}

static void reader_type_heading(uint8_t *fb, EpdRect row, const char *label, const char *value) {
    int label_width = reader_weight_button(row,0).x-row.x-22;
    int px = ui_text_fit_px(UI_TEXT_BODY,UI_MSG("字重调节"),label_width,reader_px(UI_TEXT_BODY));
    int cy = row.y+row.height/2;
    ui_text_fixed_vc(fb,row.x+12,cy,px,label,EPD_DRAW_ALIGN_LEFT,false);
    if (value && value[0]) {
        char text[192];
        copy_text(text,sizeof(text),value);
        int value_px = reader_px(UI_TEXT_CAPTION);
        fit_fixed_text(text,value_px,row.width-ui_text_fixed_width_px(px,label)-44);
        ui_text_fixed_vc(fb,row.x+row.width-12,cy,value_px,text,EPD_DRAW_ALIGN_RIGHT,false);
    }
}

static void reader_type_rule(uint8_t *fb, EpdRect row) {
    ui_hairline(fb,row.y+row.height-1,row.x,row.width,UI_GRAY_ITEM_LINE);
}

static void draw_reader_weight(uint8_t *fb, EpdRect row) {
    reader_type_heading(fb,row,UI_MSG("字重调节"),NULL);
    const char *const names[] = {UI_MSG("稍细"),UI_MSG("原始"),UI_MSG("稍粗")};
    for (int i=0; i<3; ++i) {
        EpdRect button = reader_weight_button(row,i);
        bool active = s_reader_weight == reader_weight_order[i];
        if (active) ui_fill_round_rect(fb,button,button.height/2,UI_GRAY_BLACK);
        else ui_draw_round_rect(fb,button,button.height/2,UI_GRAY_ITEM_LINE);
        int button_px = ui_text_fit_px(UI_TEXT_CAPTION,names[i],button.width-14,button.height-8);
        ui_text_fixed_vc(fb,button.x+button.width/2,button.y+button.height/2,button_px,
                         names[i],EPD_DRAW_ALIGN_CENTER,active);
    }
    reader_type_rule(fb,row);
}

static EpdRect reader_hyphen_row(void) {
    if (reader_typography_panel()) return reader_type_section(false,TYPE_HYPHEN);
    EpdRect body = reader_markdown_row(0);
    return (EpdRect){body.x,body.y+body.height,body.width,76};
}

static void draw_reader_hyphen_option(uint8_t *fb, EpdRect row) {
    reader_type_heading(fb,row,UI_MSG("英文断词"),s_reader_hyphenate?UI_MSG("开启"):UI_MSG("关闭"));
    reader_type_rule(fb,row);
}

static EpdRect reader_type_sample_rect(bool wide) {
    EpdRect row = reader_type_section(wide,TYPE_PREVIEW);
    int top = row.y+(wide ? 62 : 78);
    return (EpdRect){row.x,top,row.width,row.y+row.height-top-18};
}

static EpdRect reader_font_sample_rect(void) {
    if (book_excerpt_path(s_path)) {
        EpdRect body=reader_markdown_row(0);
        int top=body.y+body.height+4;
        return (EpdRect){24,top,636,1044-top};
    }
    if (reader_typography_panel()) return reader_type_sample_rect(false);
    EpdRect option = reader_hyphen_row();
    return (EpdRect){24,option.y+option.height+32,636,108};
}

static EpdRect reader_book_size_slider(bool wide) {
    EpdRect row = reader_type_section(wide,TYPE_SIZE);
    return (EpdRect){row.x,row.y+row.height-(wide ? 65 : 80),row.width,60};
}

static int reader_size_slot(int cell) {
    static const int order[] = {1,2,3,0};
    return order[cell];
}

static EpdRect reader_size_cell(int cell) {
    EpdRect row = reader_type_section(false,TYPE_SIZE);
    int width = row.width-84, height = row.height-90;
    return (EpdRect){row.x+42+(cell%2)*width/2,row.y+68+(cell/2)*height/2,width/2,height/2};
}

static EpdRect reader_size_button(EpdRect cell, int direction) {
    return (EpdRect){cell.x+cell.width/2+direction*cell.width/4-34,
                     cell.y+cell.height-57,68,54};
}

static const char *reader_markdown_heading_name(int index){
    static const char *const names[]={UI_MSG("正文"),UI_MSG("一级标题"),UI_MSG("二级标题"),UI_MSG("三级标题")};
    static const char *const english[]={"", "H1", "H2", "H3"};
    if (index && book_excerpt_path(s_path)) return index == 3 ? UI_MSG("摘录时间") : UI_MSG("章节标题");
    return s_reader_english&&index?english[index]:names[index];
}
static void draw_reader_size_grid(uint8_t *fb) {
    EpdRect first = reader_size_cell(0);
    ui_hairline(fb,first.y+first.height,first.x,first.width*2,UI_GRAY_ITEM_LINE);
    epd_fill_rect((EpdRect){first.x+first.width,first.y,1,first.height*2},UI_GRAY_ITEM_LINE,fb);
    int px=reader_px(UI_TEXT_CAPTION);
    if (px > 38) px=38;
    for (int i=0; i<4; ++i) {
        EpdRect cell = reader_size_cell(i);
        char value[8];
        snprintf(value,sizeof(value),"%u",s_md_sizes[reader_size_slot(i)]);
        int py = cell.y+cell.height-30;
        ui_text_fixed_vc(fb,cell.x+cell.width/2,py,px,value,EPD_DRAW_ALIGN_CENTER,false);
        for (int direction=-1; direction<=1; direction+=2) {
            EpdRect button = reader_size_button(cell,direction);
            ui_text_fixed_vc(fb,button.x+button.width/2,py,px,direction<0?"−":"+",
                             EPD_DRAW_ALIGN_CENTER,false);
        }
    }
}

static void draw_reader_size_examples(uint8_t *fb) {
    for (int i=0; i<4; ++i) {
        EpdRect cell = reader_size_cell(i);
        int slot = reader_size_slot(i), px = s_md_sizes[slot];
        const char *label = ui_message(reader_markdown_heading_name(slot));
        while (px > 16 && ttf_text_width_px(px,label) > cell.width-24) --px;
        int above=0,below=0;
        ttf_measure_line_px(px,label,&above,&below);
        while (px > 16 && above+below > 82) ttf_measure_line_px(--px,label,&above,&below);
        int x=cell.x+(cell.width-ttf_text_width_px(px,label))/2;
        int baseline=cell.y+45+(above-below)/2;
        ttf_draw_text_px(fb,x,baseline,px,label,EPD_DRAW_ALIGN_LEFT,UI_INK_BLACK,UI_INK_WHITE);
    }
}

static void draw_reader_book_size(uint8_t *fb, EpdRect slider) {
    int px=s_reader_slider==0?s_reader_preview_px:s_px;
    char value[16];
    snprintf(value,sizeof(value),"%d",px);
    draw_pill_slider(fb,slider,"","",value,px-BOOK_PX_MIN,BOOK_PX_MAX-BOOK_PX_MIN+1,0,0);
}

static void draw_reader_typography(uint8_t *fb, bool wide, int x, const char *face) {
    EpdRect font = reader_type_section(wide,TYPE_FONT);
    EpdRect weight = reader_type_section(wide,TYPE_WEIGHT);
    EpdRect size = reader_type_section(wide,TYPE_SIZE);
    EpdRect hyphen = reader_type_section(wide,TYPE_HYPHEN);
    EpdRect preview = reader_type_section(wide,TYPE_PREVIEW);
    font.x+=x; weight.x+=x; size.x+=x; hyphen.x+=x; preview.x+=x;
    reader_type_heading(fb,font,reader_font_label(),face);
    reader_type_rule(fb,font);
    draw_reader_weight(fb,weight);

    EpdRect heading = size;
    heading.height = wide ? 52 : 66;
    reader_type_heading(fb,heading,UI_MSG("字号调节"),NULL);
    if (!wide && reader_markdown_font_panel()) {
        draw_reader_size_grid(fb);
    } else {
        EpdRect slider=reader_book_size_slider(wide);
        slider.x+=x;
        if (!wide)
            ui_text_fixed_vc(fb,size.x+12,slider.y-16,reader_px(UI_TEXT_CAPTION),
                             UI_MSG("正文字号"),EPD_DRAW_ALIGN_LEFT,false);
        draw_reader_book_size(fb,slider);
    }
    reader_type_rule(fb,size);
    draw_reader_hyphen_option(fb,hyphen);
    preview.height = wide ? 52 : 66;
    reader_type_heading(fb,preview,UI_MSG("正文预览"),NULL);
}

static void reader_markdown_label(uint8_t *fb,int index,int px){
    EpdRect row=reader_markdown_row(index);
    if(!index)return;
    int above=0,below=0;ttf_measure_line_px(px,ui_message(reader_markdown_heading_name(index)),&above,&below);
    ttf_draw_text_px(fb,48,row.y+49+(above-below)/2,px,ui_message(reader_markdown_heading_name(index)),EPD_DRAW_ALIGN_LEFT,UI_INK_BLACK,UI_INK_WHITE);
}
static void reader_markdown_slider(uint8_t *fb,int index,const uint8_t sizes[4]){
    int slider=5+index,px=sizes[index],min=reader_markdown_size_min(index),max=reader_markdown_size_max(index);
    char value[16];ui_snprintf(value,sizeof(value),"%d",px);
    EpdRect r=reader_slider_rect(slider);
    if (!index || book_excerpt_path(s_path))
        reader_control_text(fb,48,r.y-22,UI_TEXT_BODY,reader_markdown_heading_name(index),EPD_DRAW_ALIGN_LEFT,false);
    draw_pill_slider(fb,r,"","",value,px-min,max-min+1,0,0);EpdRect row=reader_markdown_row(index);ui_hairline(fb,row.y+row.height-1,36,612,UI_GRAY_ITEM_LINE);
}
static void reader_excerpt_font_sample(uint8_t *fb) {
    const uint8_t *sizes = s_reader_slider >= 5 ? s_md_draft : s_md_sizes;
    const char *lines[] = {
        s_reader_english ? "Chapter (1)" : "第一章 （1）",
        "2026-12-17",
        s_reader_english ? "A short quote." : "摘自原文。",
        s_reader_english ? "Worth saving." : "保留此刻。",
    };
    const int size_slots[] = {2,3,0,0};
    EpdRect area=reader_font_sample_rect();
    int gap=(area.height-sizes[2]-sizes[3]-2*sizes[0]-16)/3;
    if (gap>14) gap=14;
    if (gap<0) gap=0;
    int y=area.y+8;
    for (size_t i=0; i<sizeof(size_slots)/sizeof(size_slots[0]); ++i) {
        int px = sizes[size_slots[i]];
        char line[64];
        copy_text(line,sizeof(line),lines[i]);
        fit_fixed_text(line,px,600);
        int above = 0, below = 0;
        ttf_measure_line_px(px,line,&above,&below);
        reader_sample_text(fb,36,y+px/2+(above-below)/2,px,line);
        y += px+gap;
    }
}

static void reader_control_font_sample(uint8_t *fb){
        if (book_excerpt_path(s_path)) { reader_excerpt_font_sample(fb); return; }
        int px=reader_markdown_font_panel()?(s_reader_slider==5?s_md_draft[0]:s_md_sizes[0]):s_reader_slider==0?s_reader_preview_px:s_px;
        EpdRect area=reader_font_sample_rect();
        if(reader_markdown_font_panel()){
            char line[128];copy_text(line,sizeof(line),s_reader_english?"The quick brown fox jumps 0123":"清风明月，阅读此刻。Aa 0123");size_t n=strlen(line);
            while(n&&ttf_text_width_px(px,line)>area.width-24){do{--n;}while(n&&((unsigned char)line[n]&0xc0)==0x80);line[n]=0;}
            int above=0,below=0;ttf_measure_line_px(px,line,&above,&below);reader_sample_text(fb,area.x+12,area.y+55+(above-below)/2,px,line);return;
        }
        char sample[160];size_t offset=reader_page_offset(s_page),n=0;
        const char *example=s_reader_language==CONTENT_LANGUAGE_VIETNAMESE?"Đọc sách Aa 0123":
            s_reader_english?"Reading Aa 0123":"阅读 Aa 0123";
        const char *at=s_text&&offset<s_text_len?s_text+offset:example;
        while(*at&&n<sizeof(sample)-5){if(*at=='\n'||*at=='\r'||*at=='\t'){sample[n++]=' ';++at;continue;}const char *end=at+1;while((*end&0xc0)==0x80)++end;size_t bytes=(size_t)(end-at);memcpy(sample+n,at,bytes);n+=bytes;at=end;}
        sample[n]=0;
        while(n&&ttf_text_width_px(px,sample)>area.width-24){do{--n;}while(n&&((unsigned char)sample[n]&0xc0)==0x80);sample[n]=0;}
        int above=0,below=0;ttf_measure_line_px(px,sample,&above,&below);
        int cy=area.y+64;
        reader_sample_text(fb,area.x+12,cy+(above-below)/2,px,sample);
        ttf_measure_line_px(px,example,&above,&below);
        reader_sample_text(fb,area.x+12,cy+px+24+(above-below)/2,px,example);
}
static void reader_control_slider_value(uint8_t *fb,int slider){
    char value[32];
    if(slider>=5&&reader_markdown_font_panel()){reader_markdown_slider(fb,slider-5,s_md_draft);return;}
    if(slider>=5){int i=slider-5;int px=s_md_draft[i],min=i?24:BOOK_PX_MIN,max=i?96:BOOK_PX_MAX;ui_snprintf(value,sizeof(value),"%d",px);reader_control_slider(fb,slider,reader_markdown_heading_name(i),value,px-min,max-min+1);}
    else if(slider==0){ui_snprintf(value,sizeof(value),"%d",s_reader_preview_px);reader_control_slider(fb,0,UI_MSG("正文字号"),value,s_reader_preview_px-BOOK_PX_MIN,BOOK_PX_MAX-BOOK_PX_MIN+1);}
    else if(slider==1){ui_snprintf(value,sizeof(value),"%d px",s_reader_preview_margin);reader_control_slider(fb,1,UI_MSG("页边距"),value,s_reader_preview_margin-BOOK_MARGIN_MIN,BOOK_MARGIN_MAX-BOOK_MARGIN_MIN+1);}
    else if(slider==2){ui_snprintf(value,sizeof(value),"%d%%",s_reader_preview_line);reader_control_slider(fb,2,UI_MSG("行距"),value,s_reader_preview_line-110,41);}
    else if(slider==3){ui_snprintf(value,sizeof(value),"%d%%",s_reader_preview_para);reader_control_slider(fb,3,UI_MSG("段距"),value,s_reader_preview_para,76);}
    else{ui_snprintf(value,sizeof(value),"%+d px",(s_reader_preview_tracking-2)*2);reader_control_slider(fb,4,UI_MSG("字间距"),value,s_reader_preview_tracking,5);}
}
// 仅擦除动态控件，在现有帧缓冲上保留正文和不变的菜单内容。/ Preserve prose and static controls in the existing framebuffer.
static EpdRect reader_control_preview(uint8_t *fb,int slider){
    bool system_controls=s_reader_panel==READER_PANEL_FONT_SETTINGS||reader_markdown_font_panel()||app_font_system_choice()[0];
    char reader_face[TTF_FONT_PATH_MAX];
    if(system_controls){copy_text(reader_face,sizeof(reader_face),ttf_font_path());app_font_activate_system();}
    ui_text_set_system_scale(true);
    EpdRect dirty;
    if(slider<0){
        int top=reader_control_top(),title=reader_px(UI_TEXT_TITLE),caption=reader_px(UI_TEXT_CAPTION),y=reader_progress_y();
        epd_fill_rect((EpdRect){0,top+1,228,title+40},UI_GRAY_WHITE,fb);
        char value[24];ui_snprintf(value,sizeof(value),"%d%%",s_progress_percent);reader_control_text(fb,114,top+28+title/2,UI_TEXT_TITLE,value,EPD_DRAW_ALIGN_CENTER,false);
        // 清除百分比值时覆盖到的同列静态标签。/ Restore the static label in the same statistics column.
        reader_control_text(fb,114,top+28+title+caption/2+14,UI_TEXT_CAPTION,UI_MSG("阅读进度"),EPD_DRAW_ALIGN_CENTER,false);
        epd_fill_rect((EpdRect){24,y-18,636,reader_actions_y()-y+18},UI_GRAY_WHITE,fb);reader_control_progress(fb);
        dirty=(EpdRect){0,top+1,684,reader_actions_y()-top-1};
    }else if(slider==0 && reader_typography_panel()){
        EpdRect slider_rect=reader_book_size_slider(false);
        EpdRect value={slider_rect.x+slider_rect.width-180,slider_rect.y-52,180,52};
        epd_fill_rect(slider_rect,UI_GRAY_WHITE,fb);
        epd_fill_rect(value,UI_GRAY_WHITE,fb);
        draw_reader_book_size(fb,slider_rect);
        dirty=ui_rect_union(slider_rect,value);
    }else{
        int row=slider>=5?slider-5:slider==0?0:slider-1-s_control_page*reader_control_rows();
        dirty=slider>=5&&reader_markdown_font_panel()?reader_markdown_row(slider-5):reader_control_row(row);epd_fill_rect(dirty,UI_GRAY_WHITE,fb);reader_control_slider_value(fb,slider);
    }
    if(system_controls)app_font_restore_reading(reader_face);
    ui_text_set_system_scale(false);
    bool excerpt_sample = slider>=5 && reader_markdown_font_panel() && book_excerpt_path(s_path);
    if(slider>=6&&reader_markdown_font_panel()&&!excerpt_sample)reader_markdown_label(fb,slider-5,s_md_draft[slider-5]);
    if(slider==0||(slider==5&&reader_markdown_font_panel())||excerpt_sample){EpdRect sample=reader_font_sample_rect();epd_fill_rect(sample,UI_GRAY_WHITE,fb);reader_control_font_sample(fb);dirty=ui_rect_union(dirty,sample);}
    return dirty;
}
static const char *reader_panel_notice(void) {
    return s_reader_notice[0] ? s_reader_notice : s_bookmark_feedback;
}
static void draw_reader_panel(uint8_t *fb){
    if(s_reader_panel==READER_PANEL_NONE)return;
    copy_text(s_reader_face_label,sizeof(s_reader_face_label),ttf_font_localized_name(ttf_font_display_name()));
    // 文字设置的缺字也由系统字库补齐。/ Missing glyphs in typography settings also use the system face.
    bool system_controls=s_view!=TOC &&
        (s_reader_panel==READER_PANEL_FONT_SETTINGS||reader_markdown_font_panel()||app_font_system_choice()[0]);
    char reader_face[TTF_FONT_PATH_MAX];
    if(system_controls){copy_text(reader_face,sizeof(reader_face),ttf_font_path());app_font_activate_system();}
    ui_text_set_system_scale(true);
    if(s_reader_panel==READER_PANEL_TOOLS)draw_reader_tools(fb);
    else if(s_reader_panel==READER_PANEL_HELP)draw_reader_help(fb);
    else{
        const char *title=UI_MSG("阅读设置");
        switch(s_reader_panel){case READER_PANEL_FONT_SETTINGS:title=UI_MSG("文字");break;case READER_PANEL_LAYOUT_SETTINGS:title=UI_MSG("版式");break;case READER_PANEL_MARKDOWN_SIZES:title=UI_MSG("文档字号");break;case READER_PANEL_FONT_PICKER:title=reader_font_label();break;case READER_PANEL_BOOKMARKS:title=UI_MSG("书签");break;case READER_PANEL_RULE_SETTINGS:title=UI_MSG("阅读线");break;case READER_PANEL_SHORTCUTS:title=UI_MSG("快捷手势");break;case READER_PANEL_BINDING:title=reader_shortcut_name(s_shortcut_slot);break;case READER_PANEL_BASIC:title=UI_MSG("基础操作");break;default:break;}
        epd_fill_rect((EpdRect){0, 0, UI_LOCK_WIDTH, 1096}, UI_GRAY_WHITE, fb);
        reader_page_status(fb);
        ui_text_set_system_scale(true);
        reader_control_header(fb,title);
        int rows=reader_control_rows(),first=s_control_page*rows;
        if (reader_typography_panel()) {
            draw_reader_typography(fb,false,0,s_reader_face_label);
            if (s_md_notice[0] && reader_markdown_font_panel())
                reader_control_text(fb,48,1056,UI_TEXT_CAPTION,s_md_notice,EPD_DRAW_ALIGN_LEFT,false);
        } else if(s_reader_panel==READER_PANEL_BASIC){draw_reader_basic(fb);}
        else if(reader_markdown_font_panel()){
            const uint8_t *sizes=s_reader_slider>=5?s_md_draft:s_md_sizes;
            reader_control_label(fb,reader_markdown_font_row(),reader_font_label(),s_reader_face_label);
            bool excerpt_document = book_excerpt_path(s_path);
            if (excerpt_document && s_reader_panel==READER_PANEL_FONT_SETTINGS)
                draw_reader_weight(fb,reader_excerpt_weight_row());
            for(int i=excerpt_document?2:1;i<4;++i) reader_markdown_slider(fb,i,sizes);
            reader_markdown_slider(fb,0,sizes);
            if (!excerpt_document) draw_reader_hyphen_option(fb,reader_hyphen_row());
            if (s_md_notice[0])
                reader_control_text(fb,36,1064,UI_TEXT_CAPTION,s_md_notice,EPD_DRAW_ALIGN_LEFT,false);
        }else if(s_reader_panel==READER_PANEL_MARKDOWN_SIZES){
            const uint8_t *sizes=s_reader_slider>=5?s_md_draft:s_md_sizes;
            for(int i=0;i<4;++i){char value[16];ui_snprintf(value,sizeof(value),"%u",sizes[i]);int min=i?24:BOOK_PX_MIN,max=i?96:BOOK_PX_MAX;reader_control_slider(fb,5+i,reader_markdown_heading_name(i),value,sizes[i]-min,max-min+1);}
            if(s_md_notice[0])reader_control_text(fb,36,990,UI_TEXT_CAPTION,s_md_notice,EPD_DRAW_ALIGN_LEFT,false);
        }else if(s_reader_panel==READER_PANEL_LAYOUT_SETTINGS){
            int count=reader_control_count();
            int margin=s_reader_slider>=0?s_reader_preview_margin:s_margin,line=s_reader_slider>=0?s_reader_preview_line:reader_layout().line,para=s_reader_slider>=0?s_reader_preview_para:reader_layout().paragraph,tracking=s_reader_slider>=0?s_reader_preview_tracking:reader_layout().tracking;
            const char *names[]={UI_MSG("页边距"),UI_MSG("行距"),UI_MSG("段距"),UI_MSG("字间距"),UI_MSG("首行缩进"),UI_MSG("阅读线")};
            for(int row=0;row<rows&&first+row<count;++row){int i=first+row;char value[32];
                if(i==0){ui_snprintf(value,sizeof(value),"%d px",margin);reader_control_slider(fb,1,names[i],value,margin-BOOK_MARGIN_MIN,BOOK_MARGIN_MAX-BOOK_MARGIN_MIN+1);}
                else if(i==1){ui_snprintf(value,sizeof(value),"%d%%",line);reader_control_slider(fb,2,names[i],value,line-110,41);}
                else if(i==2){ui_snprintf(value,sizeof(value),"%d%%",para);reader_control_slider(fb,3,names[i],value,para,76);}
                else if(i==3){ui_snprintf(value,sizeof(value),"%+d px",(tracking-2)*2);reader_control_slider(fb,4,names[i],value,tracking,5);}
                else if(i==6){
                    draw_reader_layout_modes(fb, reader_control_row(row));
                }
                else{ui_snprintf(value,sizeof(value),i==4?UI_MSG("%u 字 · 点按切换"):UI_MSG("设置 ›"),reader_layout().indent);reader_control_label(fb,reader_control_row(row),names[i],value);}
            }
        }else if(s_reader_panel==READER_PANEL_RULE_SETTINGS){
            for(int row=0;row<rows&&first+row<5;++row){int i=first+row;if(i<3)reader_rule_preview(fb,reader_control_row(row),i);else if(i==3)reader_rule_offset(fb,reader_control_row(row));else reader_control_label(fb,reader_control_row(row),UI_MSG("恢复居中"),"");}
        }else if(s_reader_panel==READER_PANEL_BOOKMARKS){
            reader_bookmarks_t marks={0};bool valid=bookmark_load(&marks);int count=valid?marks.count:0;
            for(int row=0;row<rows&&first+row<count+2;++row){int i=first+row;EpdRect r=reader_control_row(row);
                if(i==0)reader_control_label(fb,r,valid&&bookmark_contains_current(&marks)?UI_MSG("移除当前位置书签"):UI_MSG("添加当前位置书签"),"");
                else if(i==1)reader_control_label(fb,r,s_bookmark_edit?UI_MSG("结束删除书签"):UI_MSG("删除书签模式"),s_bookmark_edit?UI_MSG("开启"):UI_MSG("关闭"));
                else{reader_bookmark_entry_t *mark=&marks.entries[count-(i-2)-1];char label[160],value[48];if(book_chapter_title(mark->chapter,label,sizeof(label))!=ESP_OK)ui_snprintf(label,sizeof(label),UI_MSG("章节 %u"),mark->chapter+1);ui_snprintf(value,sizeof(value),s_bookmark_edit?UI_MSG("点按删除"):UI_MSG("%u 节 ›"),mark->chapter+1);reader_control_label(fb,r,label,value);}
            }
            if(s_bookmark_delete_confirm){epd_fill_rect((EpdRect){36,460,612,250},UI_GRAY_WHITE,fb);epd_draw_rect((EpdRect){36,460,612,250},0x88,fb);reader_control_text(fb,342,515,UI_TEXT_BODY,s_bookmark_delete_error?UI_MSG("删除失败，请重试"):UI_MSG("删除这条书签？"),EPD_DRAW_ALIGN_CENTER,false);reader_control_text(fb,185,640,UI_TEXT_BODY,UI_MSG("取消"),EPD_DRAW_ALIGN_CENTER,false);reader_control_text(fb,500,640,UI_TEXT_BODY,UI_MSG("删除"),EPD_DRAW_ALIGN_CENTER,false);}
        }else if(s_reader_panel==READER_PANEL_FONT_PICKER){
            s_reader_names_shown = 0;
            s_reader_names_settled = false;
            int count = ttf_font_picker_count(reader_font_coverage());
            if (!count)
                reader_control_text(fb,342,560,UI_TEXT_BODY,reader_empty_font_list(),EPD_DRAW_ALIGN_CENTER,false);
            for (int row = 0; row < rows && first+row < count; ++row) {
                const ttf_font_item_t *item = reader_font_item(first+row);
                const char *name = ttf_font_localized_name(item->name);
                bool selected = !strcmp(s_font_path,item->path);
                EpdRect r = reader_control_row(row), area = reader_font_name_rect(row,selected);
                int px = reader_font_name_px();
                if (ttf_name_preview_draw(fb,item,name,px,area,UI_GRAY_WHITE,false))
                    s_reader_names_shown |= 1u << row;
                else {
                    char fallback[192];
                    copy_text(fallback,sizeof(fallback),name);
                    fit_fixed_text(fallback,px,area.width);
                    ui_text_fixed_vc(fb,area.x,area.y+area.height/2,px,fallback,EPD_DRAW_ALIGN_LEFT,false);
                }
                ui_hairline(fb,r.y+r.height-1,r.x,r.width,UI_GRAY_ITEM_LINE);
                if (selected) reader_control_text(fb,r.x+r.width-12,r.y+r.height/2,UI_TEXT_CAPTION,
                                                  UI_MSG("已选择"),EPD_DRAW_ALIGN_RIGHT,false);
            }
        }else if(s_reader_panel==READER_PANEL_SHORTCUTS||s_reader_panel==READER_PANEL_BINDING){
            bool binding=s_reader_panel==READER_PANEL_BINDING;
            int count=reader_control_count();for(int row=0;row<rows&&first+row<count;++row){int i=first+row;EpdRect r=reader_control_row(row);
                unsigned slot=binding?0:reader_shortcut_list_slot(i);
                const char *name=binding?reader_action_name(i):reader_shortcut_name(slot);
                int owner=binding?reader_binding_owner(i):-1;
                const char *value=!binding?reader_shortcut_display_value(slot):owner>=0?reader_shortcut_name(owner):reader_effective_action(s_shortcut_slot)==i?UI_MSG("已选择"):"";
                ui_hairline(fb,r.y+r.height-1,r.x,r.width,UI_GRAY_ITEM_LINE);
                int detail_width=*value?ui_text_fixed_width_px(reader_px(UI_TEXT_CAPTION),value):0;
                char label[128];copy_text(label,sizeof(label),name);fit_fixed_text(label,reader_px(UI_TEXT_BODY),r.width-24-(detail_width?detail_width+20:0));
                reader_control_text(fb,48,r.y+r.height/2,UI_TEXT_BODY,label,EPD_DRAW_ALIGN_LEFT,false);
                if(*value)reader_control_text(fb,636,r.y+r.height/2,UI_TEXT_CAPTION,value,EPD_DRAW_ALIGN_RIGHT,false);
            }
        }else{
            const char *names[]={UI_MSG("基础操作"),UI_MSG("快捷手势"),UI_MSG("操作示例"),UI_MSG("定期全刷"),UI_MSG("翻页效果"),UI_MSG("显示插图")};
            for(int row=0;row<rows&&first+row<6;++row){int i=first+row;char value[48]="›";if(i==3){unsigned p=app_settings_reader_full_pages();if(p)ui_snprintf(value,sizeof(value),UI_MSG("每 %u 页"),p);else strcpy(value,UI_MSG("关闭"));}else if(i==4)strcpy(value,app_settings_reader_turn_effect()?UI_MSG("水波纹"):UI_MSG("默认"));else if(i==5)strcpy(value,app_settings_reader_hide_images()?UI_MSG("关闭"):UI_MSG("开启"));reader_control_label(fb,reader_control_row(row),names[i],value);}
        }
        reader_control_pager(fb,reader_control_count(),s_control_page);
    }
    if(s_reader_panel!=READER_PANEL_HELP)reader_control_footer(fb);
    const char *feedback = reader_panel_notice();
    if(feedback){char notice[96];copy_text(notice,sizeof(notice),feedback);fit_fixed_text(notice,reader_px(UI_TEXT_CAPTION),600);reader_control_text(fb,342,s_reader_panel==READER_PANEL_TOOLS?reader_control_top()-24:198,UI_TEXT_CAPTION,notice,EPD_DRAW_ALIGN_CENTER,false);}
    if(system_controls)app_font_restore_reading(reader_face);
    ui_text_set_system_scale(false);
    if(s_reader_panel==READER_PANEL_FONT_SETTINGS||reader_markdown_font_panel())reader_control_font_sample(fb);
    if (reader_typography_panel() && reader_markdown_font_panel()) {
        draw_reader_size_examples(fb);
    } else if(reader_markdown_font_panel() && !book_excerpt_path(s_path)){
        const uint8_t *sizes=s_reader_slider>=5?s_md_draft:s_md_sizes;
        for(int i=1;i<4;++i)reader_markdown_label(fb,i,sizes[i]);
    }
}
