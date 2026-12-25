/* SPDX-License-Identifier: Apache-2.0
 * 中文：原版首页和手势，图书读取虚拟 SD，硬件状态为样例。
 * English: Production home and gestures over virtual SD and modeled hardware.
 */
#define app_dashboard simulator_descriptor_dashboard
#include "../../main/apps/app_dashboard.c"
extern void simulator_standard_font_wifi_roundtrip(app_ctx_t *ctx);
static void replay_font_setup(app_ctx_t *ctx) {
 if (!ui_standard_font_visible(STANDARD_FONT_HOME) && !ui_standard_font_visible(STANDARD_DICTIONARY_HOME)) return;
 simulator_standard_font_wifi_roundtrip(ctx);
 if (!ctx->request_app) on_tick(ctx);
}
#define SIM_REPLAY_TICK replay_font_setup
#include "replay.h"
#include "app_registry.h"
#include "ui_prepare_splash.h"
extern int simulator_route;
void simulator_dashboard(uint8_t *fb,const uint32_t *days,const char *events){
 app_ctx_t ctx={.fb=fb,.now_ms=1000};on_enter(&ctx);
 if(getenv("PICO_SIM_FIRST_SETUP_DEMO")){
     int64_t deadline=esp_timer_get_time()+UI_PREPARE_SPLASH_BUDGET_MS*1000;
     app_dashboard_prepare_startup(deadline - UI_PREPARE_SPLASH_BUDGET_MS*500);
     app_book_prepare_startup_content(deadline);
 }
 for (int i=0;i<HOME_WIDGET_SLOT_COUNT+2 && s_home_load!=HOME_READY;++i) {ctx.now_ms=s_home_next_ms+1;on_tick(&ctx);}
 on_tick(&ctx);on_tick(&ctx);
 s_reading_days_valid=true;memcpy(s_reading_days,days,30*sizeof(*days));
 const char *day=getenv("PICO_SIM_HOME_DAY");if(day){unsigned long value=strtoul(day,NULL,10);if(value>=19723&&value<50000)s_reading_end_day=(uint32_t)value;}
 prepare_quote_bitmap();
 simulator_replay(&ctx,on_gesture,on_key,events);render(&ctx,fb);
 if(ctx.request_app)simulator_route=app_index_of(ctx.request_app);
}

int simulator_home_geometry(int item) {
 home_geometry_t g=home_geometry();
 const int values[]={g.list_y,g.row_height,g.rows,g.grid_y,g.col_x,g.col_step,g.row_step,g.month_x,g.week_y,HOME_RECORD_TOP,g.recent_rule};
 return item>=0 && item<(int)(sizeof(values)/sizeof(values[0]))?values[item]:0;
}

int simulator_home_cover_geometry(unsigned part) {
 home_book_t *item=s_current.path[0]?&s_current:&s_recent[0];
 if(!item->path[0])return 0;
 EpdRect image=home_featured_layout(item).cover;
 const int values[]={image.x,image.y,image.width,image.height,(int)item->cover_width,(int)item->cover_height};
 return part<6?values[part]:0;
}

int simulator_history_state(unsigned part) {
 const int values[]={s_history_open,s_history_target_open,s_history_page,history_pages(),s_history_count,(int)s_history_first,(int)s_history_today,history_rows(),history_row_height(),s_history_target_open?s_history_target_draft:0,history_list_top()};
 return part<11?values[part]:0;
}
EpdRect simulator_history_target_slider(void) {
    return s_history_target_open ? history_target_slider_rect() : (EpdRect){0};
}
unsigned long long simulator_history_seconds(unsigned row){return row<HOME_HISTORY_MAX_ROWS?s_history_seconds[row]:0;}

bool simulator_home_has_documents(void){return s_has_documents;}
const char *simulator_home_list_path(unsigned row){const char *path=recent_list_path(row);return path?path:"";}
const char *simulator_home_featured_path(void){return s_current.path[0]?s_current.path:s_recent[0].path;}
const char *simulator_home_featured_title(void){return s_current.path[0]?s_current.title:s_recent[0].title;}

unsigned simulator_reading_target(void){return content_home_widget_target(s_history_slot);}

// 直接观察实际首页数据，避免测试另算百分比。/ Observe actual Home state rather than recalculating progress in tests.
int simulator_home_progress(int row){if(row<0){home_book_t *b=s_current.path[0]?&s_current:&s_recent[0];return b->has_progress?b->progress.pct:-1;}if(s_has_documents)return (unsigned)row<s_recent_document_count?s_recent_documents[row].pct:-1;home_book_t *b=recent_book_row((size_t)row);return b&&b->has_progress?b->progress.pct:-1;}
