/* SPDX-License-Identifier: Apache-2.0
 * 中文：复用 rc58 的真实书源、书架、阅读绘制及手势，仅操作虚拟存储。
 * English: rc58 book sources, shelf, rendering and gestures over virtual storage.
 */
#include "settings.h"
#define app_book simulator_descriptor_book
#include "../../main/apps/app_book.c"
#include "ui_gesture.h"
#include "ble_pager_preview.h"
static ui_gesture_t s_sim_reader_gesture;
extern unsigned ttf_sim_font_loads;
static unsigned s_sim_event_draws,s_sim_event_loads,s_sim_area_updates,s_sim_area_violations;
static unsigned s_sim_shelf_metadata_refreshes;
static void simulator_reader_present(app_ctx_t *ctx,app_redraw_t redraw){
    // 与真实主循环一致：整页刷新会取消未完成的手势。/ Mirror main-loop cancellation before page redraws.
    if(redraw==APP_REDRAW_PAGE||redraw==APP_REDRAW_FULL){
        if(s_sim_reader_gesture.active){
            ui_gesture_event_t cancel={.type=UI_GESTURE_CANCEL,.x0=s_sim_reader_gesture.x0,.y0=s_sim_reader_gesture.y0,.x=s_sim_reader_gesture.x,.y=s_sim_reader_gesture.y};
            gesture_event(ctx,&cancel);
        }
        ui_gesture_reset(&s_sim_reader_gesture);
        if(s_water_turn_pending&&reader_landscape()){
            present(ctx,redraw);
        }else{
            render(ctx,ctx->fb);
            s_presented_view=s_view;
        }
    }
}
static void simulator_settle_documents(app_ctx_t *ctx){
    if (s_view != DOCUMENTS || getenv("PICO_SIM_PAUSE_DOCUMENT_LOADING")) return;
    if (document_preview_visible(ctx) && ctx->now_ms < s_document_reconcile_ms)
        ctx->now_ms = s_document_reconcile_ms;
    for (int i=0; i<512 && s_document_scan_pending; ++i)
        simulator_reader_present(ctx,on_tick(ctx));
    document_preview_save();
}
static void simulator_settle_toc(app_ctx_t *ctx){
    int rows=reader_landscape()?WIDE_TOC_ROWS:BOOK_TOC_ROWS;
    for (int i=0;i<(rows+1)*(BOOK_SUBTOC_MAX+1);++i) {
        book_subtoc_update_t update=reader_toc_idle(ctx);
        if (update==BOOK_SUBTOC_IDLE) break;
        if (update==BOOK_SUBTOC_REDRAW) simulator_reader_present(ctx,APP_REDRAW_PAGE);
    }
}
static app_redraw_t simulator_reader_event(app_ctx_t *ctx,const ui_gesture_event_t *event){
    // 可选宿主检查：AREA不得改动声明区域之外的像素。/ Optional host check: AREA may not modify pixels outside its hint.
    uint8_t *before=getenv("PICO_SIM_VERIFY_AREAS")?malloc(684*1216/2):NULL;
    if(before)memcpy(before,ctx->fb,684*1216/2);
    app_redraw_t redraw=gesture_event(ctx,event);
    if(redraw==APP_REDRAW_AREA){
        ++s_sim_area_updates;
        if(before)for(int y=0;y<1216;++y)for(int x=0;x<684;++x){
            bool inside=x>=s_area.x&&x<s_area.x+s_area.width&&y>=s_area.y&&y<s_area.y+s_area.height;
            if(!inside&&epd_get_pixel(x,y,684,1216,before)!=epd_get_pixel(x,y,684,1216,ctx->fb))++s_sim_area_violations;
        }
    }
    free(before);simulator_reader_present(ctx,redraw);
    if(!ctx->touch)simulator_settle_documents(ctx);
    return redraw;
}
static void simulator_reader_raw(app_ctx_t *ctx,char type,unsigned x,unsigned y){
    cst836u_touch_t touch={.touched=type!='e',.count=type=='e'?0:type=='n'?2:1,.x=x,.y=y};
    touch.points[0].x=x;touch.points[0].y=y;touch.points[1].x=x+60;touch.points[1].y=y;
    ctx->touch=&touch;ctx->pressed=type=='b';ctx->released=type=='e';
    ui_gesture_event_t event;if(ui_gesture_feed(&s_sim_reader_gesture,ctx,&event))simulator_reader_event(ctx,&event);
    simulator_reader_present(ctx,on_tick(ctx));ctx->touch=NULL;ctx->pressed=ctx->released=false;
    if(type=='e')simulator_settle_documents(ctx);
}
#define SIM_REPLAY_RAW(ctx,type,x,y) simulator_reader_raw(ctx,type,x,y)
#define SIM_REPLAY_SHORTCUT(ctx,slot) reader_execute_shortcut(ctx,slot)
#define SIM_REPLAY_PAGER(ctx,button) do { \
    int action=simulator_ble_pager_press(button, app_book_bluetooth_page_ready()); \
    if(action)simulator_reader_present(ctx,app_book_bluetooth_turn(ctx,action)); \
} while(0)
#define SIM_REPLAY_KEY_LONG(ctx,key) simulator_reader_present(ctx,on_key_long(ctx,key))
#define SIM_REPLAY_TICK(ctx) simulator_settle_toc(ctx)
#define SIM_REPLAY_WAIT(ctx,ms) do { (ctx)->now_ms+=(ms); simulator_reader_present(ctx,on_tick(ctx)); } while (0)
#include "replay.h"
extern int simulator_route,simulator_book_view,simulator_reader_panel,simulator_reader_page,simulator_reader_px;
extern bool simulator_reader_fullscreen,simulator_toc_jump;
unsigned simulator_reader_progress(void){return percent(s_page);}
bool simulator_excerpts_requested(void){return s_excerpt_catalog_requested;}
bool simulator_excerpts_catalog(void){return s_excerpt_catalog;}
int simulator_excerpt_panel(void){return s_excerpt_panel;}
bool simulator_excerpt_jump(void){return s_excerpt_jump;}
const char *simulator_excerpt_text(void){
    return s_excerpt_panel && s_excerpt_entry ? s_excerpt_entry->text : "";
}
bool simulator_excerpt_saved(void) { return s_excerpt_saved_until != 0; }
const char *simulator_dictionary_excerpt_label(void) {
    return s_dictionary.open ? ui_message(reader_dictionary_excerpt_label()) : "";
}
size_t simulator_excerpt_first(void) { return s_excerpt_first; }
size_t simulator_excerpt_rows(void) { return excerpt_rows(reader_excerpt_surface()); }
static int simulator_excerpt_step(unsigned part) {
    static const int steps[] = {-2,-1,1,2};
    return steps[(part-3)%4];
}
bool simulator_excerpt_arrow_enabled(unsigned part) {
    int step = simulator_excerpt_step(part);
    if (s_dictionary.open) return abs(step)==1;
    size_t start, end;
    return s_excerpt_panel == EXCERPT_PREVIEW && !s_excerpt_saved_until &&
        excerpt_move_edge((part-3)/4,step,&start,&end);
}
int simulator_excerpt_control(unsigned part, bool x){
    EpdRect screen = reader_excerpt_surface();
    EpdRect r = {0};
    if (s_excerpt_jump && part < 2) r = excerpt_jump_control((int)part);
    else if (s_excerpt_panel == EXCERPT_PREVIEW) {
        EpdRect card = reader_excerpt_preview();
        if (part < 2) r = excerpt_action(card,(int)part,2);
        else if (part == 2) r = excerpt_dictionary_action(card);
        else if (part < 11) r = reader_range_arrow_rect(card,(part-3)/4,simulator_excerpt_step(part));
    } else if ((s_excerpt_panel == EXCERPT_ACTIONS || s_excerpt_confirm) && part < 2)
        r = excerpt_action(excerpt_sheet(screen),(int)part,2);
    else if (s_excerpt_panel == EXCERPT_DETAIL && !s_excerpt_confirm) {
        if (part < 3) r = excerpt_action(screen,(int)part,3);
        else if (part < 5) r = ui_nav_pager_button(excerpt_detail_pager(screen),part==3 ? -1 : 1);
    } else if (s_excerpt_panel == EXCERPT_LIST) {
        if (part < 2) r = ui_nav_pager_button(excerpt_pager(screen),part ? 1 : -1);
        else if (part-2 < excerpt_rows(screen)) r = excerpt_row(screen,part-2);
    } else if (s_dictionary.open) {
        if (part == 0) r = excerpt_dictionary_action(s_dictionary.card);
        else if (part >= 3 && part < 11)
            r = reader_range_arrow_rect(s_dictionary.card,(part-3)/4,simulator_excerpt_step(part));
    }
    int a = x ? r.x+r.width/2 : r.y+r.height/2;
    if (!reader_landscape()) return a;
    return x ? (s_reader_landscape_reverse ? r.y+r.height/2 : UI_LOCK_WIDTH-1-r.y-r.height/2) :
        (s_reader_landscape_reverse ? UI_LOCK_HEIGHT-1-r.x-r.width/2 : r.x+r.width/2);
}
bool simulator_dictionary_open(void) { return s_dictionary.open; }
int simulator_dictionary_geometry(unsigned item) {
    if (!s_dictionary.open) return 0;
    EpdRect card = s_dictionary.card, start = reader_range_arrow_rect(card,0,-1),
            end = reader_range_arrow_rect(card,1,1);
    EpdRect selected = reader_dictionary_bounds(&s_dictionary.selection);
    const int values[] = {card.x,card.y,card.width,card.height,start.x+start.width/2,start.y+start.height/2,
                          end.x+end.width/2,end.y+end.height/2,selected.x,selected.y,selected.width,selected.height,(int)s_dictionary.page,
                          (int)s_dictionary.pages};
    return item < sizeof(values)/sizeof(values[0]) ? values[item] : 0;
}
int simulator_dictionary_result(void) { return s_dictionary.result; }
const char *simulator_dictionary_name(void) { return s_dictionary.name; }
const char *simulator_dictionary_label(void) {
    static char label[DICTIONARY_NAME_MAX];
    reader_dictionary_label(s_dictionary.name,label);
    return label;
}
const char *simulator_dictionary_target(void) { return s_dictionary.switch_to; }
const char *simulator_dictionary_word(void) { return s_dictionary.word; }
const char *simulator_dictionary_definition(void) { return s_dictionary.definition; }
const char *simulator_dictionary_pronunciation(void) { return s_dictionary.pronunciation; }
size_t simulator_reader_toc_rows(void){return book_toc_entry_count();}
const char *simulator_reader_progress_status(void){
    static char status[176];
    reader_progress_status(status,sizeof(status),percent(s_page));
    return status;
}
bool simulator_document_image_ready(void){
    if(book_kind()!=BOOK_KIND_MARKDOWN)return false;
    for(int i=0;i<s_page_image_count;++i)if(s_page_images[i].gray)return true;
    return s_inline_gray&&book_layout_page_image(s_page)==s_inline_index;
}
bool simulator_reader_image_slot(unsigned i,int *x,int *y,int *w,int *h){
    EpdRect bounds;
    if(!reader_image_slot(s_page,(int)i,NULL,&bounds))return false;
    *x=bounds.x;*y=bounds.y;*w=bounds.width;*h=bounds.height;return true;
}
bool simulator_document_zoom(void){return false;}
unsigned simulator_document_image_top(void){return 0;}
size_t simulator_document_count(void){return document_visible_count();}
int simulator_document_preview_rows(void){
    app_ctx_t ctx={.leaf=0};
    return s_view==DOCUMENTS && document_preview_visible(&ctx) ? s_document_preview->count : 0;
}
bool simulator_document_starred_only(void){return s_document_starred_only;}
bool simulator_document_menu(void){return s_document_menu;}
bool simulator_document_delete_confirm(void){return s_document_delete_confirm;}
const char *simulator_document_item(unsigned i){
    if(i < (unsigned)simulator_document_preview_rows())return s_document_preview->entries[i].path;
    const document_entry_t *d=document_visible_at(i);return d?d->path:"";
}
const char *simulator_document_first(void){return simulator_document_item(0);}
const char *simulator_shelf_item(unsigned i) {
    const shelf_entry_t *row = i <= INT_MAX ? shelf_entry_at((int)i) : NULL;
    return row ? row->path : "";
}
const char *simulator_shelf_title(unsigned row) {
    const shelf_entry_t *item = s_view == SHELF && row < (unsigned)shelf_rows()
        ? shelf_entry_at(simulator_reader_page * shelf_rows() + (int)row) : NULL;
    return item ? item->name : "";
}
unsigned simulator_shelf_metadata_refreshes(void) { return s_sim_shelf_metadata_refreshes; }
const char *simulator_visible_book_title(void) {
    return s_view == BOOK_INTRO ? s_intro.title : s_book_title;
}
int simulator_list_progress(bool documents,unsigned i){
    if (!documents) {
        const shelf_entry_t *row = i <= INT_MAX ? shelf_entry_at((int)i) : NULL;
        return row && row->has_progress ? row->pct : -1;
    }
    const document_entry_t *d=document_visible_at(i);return d&&d->has_progress?d->pct:-1;
}
bool simulator_content_sort_open(void){return s_sort_open;}
int simulator_content_card_geometry(unsigned i){
    bool documents=s_view==DOCUMENTS&&s_document_menu;
    if(!documents&&s_view!=MANAGE)return 0;
    ui_action_card_t card=documents?details_card(s_document_delete_confirm||s_document_clear_confirm,s_document_message):
                                   details_card(s_clear_confirm,s_manage_message);
    int actions = documents && s_excerpt_catalog ? 2 : DETAIL_ACTIONS;
    EpdRect action=ui_nav_action_button(0,actions),close=card.close;
    const int values[]={card.top,UI_NAV_TOP,action.x,action.y,action.width,action.height,
                        close.x,close.y,close.width,close.height};
    return i<sizeof(values)/sizeof(values[0])?values[i]:0;
}
unsigned simulator_content_sort_mode(bool documents){return documents?s_document_options.mode:s_book_options.mode;}
bool simulator_shelf_indexed(void){return s_shelf_paged;}
const char *simulator_book_path(void){return s_requested_open[0] ? s_requested_open : s_view == BOOK_INTRO ? s_intro.path : s_path;}
unsigned simulator_reader_bookmark_count(void){return bookmark_count();}
unsigned simulator_reader_binding(unsigned slot){return reader_input_action(slot);}
bool simulator_reader_hold_lookup(void){return reader_input_hold_dictionary();}
int simulator_reader_margin(void){return body_rect().x;}
size_t simulator_reader_offset(void){return reader_page_offset(s_page);}
size_t simulator_reader_chapter(void){return s_chapter;}
const char *simulator_reader_section_caption(void){
    static char caption[128];
    caption[0]=0;
    if(s_view==READING)reader_footer_chapter_name(caption,sizeof(caption));
    return caption;
}
unsigned simulator_reader_chapter_lead_height(void){return s_chapter_lead_height;}
bool simulator_reader_note_open(void){return s_note_open;}
const char *simulator_reader_note_return_label(void){return s_note_open ? ui_message(reader_note_return_label()) : "";}
int simulator_reader_note_card_top(void){return s_note_card ? reader_note_card_rect(s_note_card).y : 0;}
const char *simulator_reader_note_card_text(void){return s_note_card ? s_note_card->text + s_note_card->body_offset : "";}
const char *simulator_reader_note_card_title(void){return s_note_card ? s_note_card->text : "";}
int simulator_reader_note_card_px(void){return s_note_card ? s_note_card->px : 0;}
int simulator_reader_progress_geometry(unsigned index){return index==0?reader_progress_y():index==1?reader_actions_y():reader_actions_height();}
int simulator_reader_control_geometry(unsigned index){return index==0?reader_control_top():index==1?reader_row_height():reader_control_rows();}
int simulator_reader_layout(void){return s_reader_fullscreen?(s_reader_immersive?2:1):0;}
const char *simulator_reader_markdown_heading(int index){return ui_message(reader_markdown_heading_name(index));}
bool simulator_reader_english(void){return s_reader_english;}
bool simulator_reader_hyphenation(void){return s_reader_hyphenate;}
unsigned simulator_reader_weight(void){return s_reader_weight;}
int simulator_reader_hyphen_y(void){EpdRect row=reader_landscape()?wide_hyphen_row():reader_hyphen_row();return row.y+row.height/2;}
bool simulator_reader_vertical(void){return reader_book_vertical();}
int simulator_reader_font_count(void){return ttf_font_picker_count(reader_font_coverage());}
int simulator_reader_tap_layout(void){return reader_input_tap_layout();}
int simulator_markdown_slider_y(unsigned index){EpdRect r=reader_markdown_slider_rect((int)index);return r.y+r.height/2;}
unsigned simulator_reader_perf(unsigned i){return i==0?s_sim_event_draws:i==1?s_sim_event_loads:i==2?s_sim_area_updates:s_sim_area_violations;}
unsigned simulator_reader_water_turns(void){return s_sim_water_turns;}
int simulator_reader_detail_page(void){return s_control_page;}
int simulator_toc_percent(void){return s_toc_jump_percent;}
bool simulator_toc_drag(void){return s_toc_jump_drag;}
// 宿主每帧完成有限个空闲书架任务；硬件仍逐本处理。
// Settle bounded idle shelf jobs per host frame; hardware still handles one book at a time.
static void simulator_settle_shelf(app_ctx_t *ctx){
 if(getenv("PICO_SIM_SHELF_STARTUP")||getenv("PICO_SIM_READER_WAKE_PREPARE"))return;
 if(s_view!=SHELF&&s_view!=MANAGE)return;
 if(app_settings_shelf_list()){
     if(s_view==SHELF && !s_sort_open)
         for(int i=0;i<shelf_rows();++i)
             if(shelf_metadata_tick(ctx)==APP_REDRAW_AREA)++s_sim_shelf_metadata_refreshes;
     return;
 }
 book_view_t view=s_view;s_view=SHELF;prepare_covers(ctx);
 app_ctx_t idle=*ctx;idle.touch=NULL;idle.pressed=idle.released=idle.consumed=false;
 for(int i=0;i<2*BOOK_ROWS&&s_cover_pending_mask;++i){
     idle.now_ms=s_cover_next_ms+1;
     (void)on_tick(&idle);
 }
 s_view=view;
 if(s_view==SHELF && !s_sort_open)for(int i=0;i<shelf_rows();++i)(void)shelf_metadata_tick(&idle);
}
size_t simulator_book(uint8_t *fb,int view,int panel,int page,int px,const char *path,const char *events){
 const bool excerpts = view == DOCUMENTS+1;
 if (excerpts) { view = DOCUMENTS; app_book_request_excerpts(); }
 if(view!=BOOK_INTRO&&(view<SHELF||view>DOCUMENTS||(view>MANAGE&&view<SEARCH)))return 0;
 if(panel==6||panel==8)panel=READER_PANEL_TOOLS;
 if(panel==10)panel=READER_PANEL_SHORTCUTS;
 shelf_perf_init();
 s_reader_landscape_reverse = getenv("PICO_SIM_READER_REVERSE") != NULL;
 if(getenv("PICO_SIM_SHELF_STARTUP"))app_book_prepare_startup_content(esp_timer_get_time()+3500000);
 app_ctx_t ctx={.fb=fb,.now_ms=1000};on_enter(&ctx);
 if(!excerpts&&(!getenv("PICO_SIM_SHELF_INDEX") || s_scan_pending))scan_shelf(&ctx);
 s_scan_pending=false;
 if(getenv("PICO_SIM_SHELF_INDEX"))shelf_index_publish();
 if(view==DOCUMENTS&&!excerpts)ensure_documents();
 // -1只表示阅读续读；列表页必须从非负页码开始。/ -1 requests reader resume; list pages must start at a nonnegative index.
 ctx.leaf=(view!=READING&&view!=TOC)?(page<0?0:page):0;
 if(view==BOOK_INTRO) {
     const shelf_entry_t *entry = NULL;
     if (!book_intro_eligible(path)) {
         if (s_count) { entry = &s_shelf[0]; path = entry->path; }
         else view = SHELF;
     }
     if (view == BOOK_INTRO && !book_intro_begin(path, entry, page == -2)) return 0;
 }
 if(view==READING||view==TOC){
   if(!open_book(&ctx,path))return 0;
   // -1是跨页面打开的续读请求；按原文字节位置重排，不用界面的默认第0页覆盖它。
   // -1 requests resume across app routes; reflow the saved text offset instead of overriding it with UI page zero.
   size_t resume_offset=reader_page_offset(s_page);
   s_reader_fullscreen=panel==100||reader_layout().fullscreen;s_reader_immersive=reader_layout().immersive;if(book_kind()!=BOOK_KIND_MARKDOWN&&px>0)s_px=px;
   if(!load_chapter(&ctx,s_chapter,page<0?resume_offset:0,false))return 0;
   if(page>=0)s_page=(size_t)page;
   if(s_page>=book_layout_page_count())s_page=book_layout_page_count()-1;prepare_inline_image();
   if(view==READING&&getenv("PICO_SIM_READER_WAKE_PREPARE")) {
       app_font_activate_system();
       app_book_prepare_startup_content(esp_timer_get_time()+5000000);
       app_font_restore_reading(s_font_path);
   }
 }
 if(panel==READER_PANEL_FONT_PICKER)ttf_font_picker_begin(book_store_revision(),book_index_cache_epoch());
 if(view==TOC)app_font_activate_system();
 s_view=(book_view_t)view;s_reader_panel=view==READING?(reader_panel_t)panel:READER_PANEL_NONE;
 if(view==DOCUMENTS)s_document_mode=true;
 s_reader_fullscreen=panel==100||reader_layout().fullscreen;s_reader_immersive=reader_layout().immersive;if(panel==100)s_reader_panel=READER_PANEL_NONE;
 if(view==TOC){s_toc_jump_open=panel==1;s_toc_jump_percent=45;}
 if(s_count)s_managed=s_shelf[0];
 if(view==EDIT)editor_start(false);
 if(view==SEARCH){s_search_parent=SHELF;ui_text_input_open(&s_search_input,s_search_draft,sizeof(s_search_draft),true,false,UI_INPUT_ENGLISH);}
 simulator_settle_shelf(&ctx);
 if(s_view==BOOK_INTRO){
     app_ctx_t idle=ctx;idle.touch=NULL;idle.pressed=idle.released=idle.consumed=false;
     for (int pass = 0; pass < 2; ++pass) (void)book_intro_tick(&idle);
 }
 render(&ctx,fb);s_presented_view=s_view;
 simulator_settle_documents(&ctx);
 simulator_settle_toc(&ctx);
 unsigned draws=s_sim_reader_draws,loads=ttf_sim_font_loads;
 simulator_replay(&ctx,simulator_reader_event,on_key,events);
 s_sim_event_draws=s_sim_reader_draws-draws;s_sim_event_loads=ttf_sim_font_loads-loads;
 // 宿主每帧是独立进程；退出前保存内存中的当前位置，模拟真机离页的保存边界。
 // Each host frame is a separate process; persist its current position to model the hardware leave-page save boundary.
 if(s_text&&(s_view==READING||s_view==TOC)){save_progress();book_time_checkpoint();}
 simulator_settle_shelf(&ctx);
 if(s_view==BOOK_INTRO){
     app_ctx_t idle=ctx;idle.touch=NULL;idle.pressed=idle.released=idle.consumed=false;
     for (int pass = 0; pass < 2; ++pass) (void)book_intro_tick(&idle);
 }
 render(&ctx,fb);
 if(getenv("PICO_SIM_SHELF_INDEX") && s_view==SHELF && !s_sort_open) shelf_index_publish();
 if(s_view==READING&&s_reader_panel==READER_PANEL_FONT_PICKER&&!getenv("PICO_SIM_DEFER_FONT_NAMES")){
     ctx.consumed=ctx.pressed=ctx.released=false;
     for(int i=0;i<=(reader_landscape()?wide_detail_rows():reader_control_rows())+1&&!s_reader_names_settled;++i){
         ctx.now_ms+=400;
         simulator_reader_present(&ctx,reader_landscape()?wide_font_preview_tick(&ctx):reader_font_preview_tick(&ctx));
     }
 }
 shelf_perf_finish();
 shelf_perf_poll(true);
 if(ctx.request_app)simulator_route=app_index_of(ctx.request_app);
 simulator_toc_jump=s_toc_jump_open;simulator_book_view=s_view;simulator_reader_panel=s_reader_panel;simulator_reader_fullscreen=s_reader_fullscreen;simulator_reader_page=s_view==READING?s_page:ctx.leaf;simulator_reader_px=s_px;
 size_t pages=s_view==READING?book_layout_page_count():(size_t)leaves();
 /* 退出进程时由 OS 回收；保留路径供 render 输出，不模拟实际关书。
  * OS reclaims this one-frame process; preserve source path for renderer metadata. */
 return pages?pages:1;
}

bool simulator_markdown_committed(void){return s_md_committed;}
unsigned simulator_markdown_size(unsigned index){return index<4?(s_reader_slider>=5?s_md_draft[index]:s_md_sizes[index]):0;}

int simulator_document_rows(void){return document_rows();}
int simulator_document_row_top(void){return document_row(0).y;}
int simulator_document_row_height(void){return document_row_step();}

const char *simulator_document_page_first(void){return simulator_document_item((unsigned)(simulator_reader_page*document_rows()));}

int simulator_shelf_geometry(unsigned row,unsigned part){
 if(row>=(unsigned)shelf_rows())return 0;
 EpdRect card=shelf_item_rect((int)row);
 if(app_settings_shelf_list()){
     const int fields[]={card.x,card.y,card.width,card.height};
     return part<4?fields[part]:0;
 }
 EpdRect image=shelf_image_rect(card,(int)row),track=shelf_progress_rect(card);
 int fields[]={card.x,card.y,card.width,card.height,image.x,image.y,image.width,image.height,(int)s_covers[row].width,(int)s_covers[row].height,track.x,track.y,track.width,track.height};
 return part<14?fields[part]:0;
}
int simulator_shelf_geometry_rows(void){return app_settings_shelf_list()?shelf_rows():9;}
