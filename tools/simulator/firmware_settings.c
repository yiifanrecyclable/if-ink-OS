/* SPDX-License-Identifier: Apache-2.0
 * 中文：直接编译正式设置页；宿主禁止修改系统时钟。
 * English: Compile production settings UI; never change the host clock.
 */
#include <sys/time.h>
static int preview_settimeofday(const struct timeval *t,const void *zone){(void)t;(void)zone;return 0;}
#define settimeofday preview_settimeofday
#define app_device_settings simulator_descriptor_settings
#include "../../main/apps/app_device_settings.c"
#include "ble_pager_preview.h"
extern void simulator_standard_font_wifi_roundtrip(app_ctx_t *ctx);
static void preview_settings_tick(app_ctx_t *ctx){
 if(s_page==SETTINGS_BLE_PAGER){
     simulator_ble_pager_tick(ctx->now_ms);
     if(on_tick(ctx)==APP_REDRAW_PAGE)render(ctx,ctx->fb);
     return;
 }
 bool resource = ui_standard_font_visible(STANDARD_FONT_SETTINGS) || ui_standard_font_visible(STANDARD_INPUT_SETTINGS) || ui_dictionary_catalog_visible();
 if(resource)simulator_standard_font_wifi_roundtrip(ctx);
 if(wallpaper_picker_page()||ui_nav_notice_text()[0]||resource)(void)on_tick(ctx);
}
#define SIM_REPLAY_RAW(ctx,type,x,y) do {if((type)=='n')(ctx)->now_ms+=(x);} while(0)
#define SIM_REPLAY_TICK(ctx) preview_settings_tick(ctx)
#define SIM_REPLAY_PAGER(ctx,button) do { if(s_page==SETTINGS_BLE_PAGER)simulator_ble_pager_press(button,false); } while(0)
#include "replay.h"
extern int simulator_route;
static app_redraw_t preview_settings_gesture(app_ctx_t *ctx,const ui_gesture_event_t *event){
 if(s_page==SETTINGS_BLE_PAGER)preview_settings_tick(ctx);
 if(s_page==SETTINGS_ONLINE_UPDATE)(void)on_tick(ctx);
 app_redraw_t result=on_gesture(ctx,event);
 if(app_settings_take_save_error()!=ESP_OK){ui_nav_notice_show(UI_MSG("保存失败，请重试"),ctx->now_ms);result=APP_REDRAW_PAGE;}
 if(getenv("PICO_SIM_SETTINGS_LIVE_REFRESH")){
     if(!settings_present(ctx,result)&&(result==APP_REDRAW_PAGE||result==APP_REDRAW_FULL))render(ctx,ctx->fb);
     return result;
 }
 if(s_page==SETTINGS_ONLINE_UPDATE)(void)on_tick(ctx);
 if(s_page==SETTINGS_WALLPAPER_PREVIEW&&(result==APP_REDRAW_PAGE||result==APP_REDRAW_FULL))render(ctx,ctx->fb);
 if(s_page==SETTINGS_BLE_PAGER&&result==APP_REDRAW_PAGE)render(ctx,ctx->fb);
 return result;
}
int simulator_system_font_count(void){
 return s_page==SETTINGS_SYSTEM_FONT?font_list_count():0;
}
extern int simulator_cloud_page;
bool simulator_restore_nutstore_picker(cloud_folder_picker_t *picker, unsigned page);

int simulator_settings(uint8_t *fb,int page,int folder_page,const char *events){
 if(page==SETTINGS_BANNER_BROWSER||page==SETTINGS_BANNER_IMAGE)page=SETTINGS_HOME_QUOTE;
 if(page==6)page=5;if(page==8)page=9;
 // 已退役的手动日志页面返回设置首页。/ Retired manual-log links return to Settings.
 if(page==33)page=SETTINGS_MAIN;
 if(page==SETTINGS_RETIRED_25)page=SETTINGS_TIME;
 bool quote=page==23;
 if(quote||page==SETTINGS_QUOTE_FONT||page==SETTINGS_HOME_QUOTE||page==47)app_device_settings_request_home_quote(page==47?1:0);
 if(page==47)page=SETTINGS_HOME_QUOTE;
 app_ctx_t ctx={.fb=fb,.now_ms=1000};on_enter(&ctx);
 s_banner_text_tab=quote||page==SETTINGS_QUOTE_FONT;
 if(quote)home_quote_editor_open();
 if(page==SETTINGS_SYSTEM_FONT)system_font_picker_open();
 if(page==SETTINGS_DICTIONARY){s_main_group=SETTINGS_DEVICE;ui_dictionary_catalog_open();}
 if(page==SETTINGS_INPUT){s_main_group=SETTINGS_DEVICE;ui_standard_font_open(STANDARD_INPUT_SETTINGS);}
 if(page==SETTINGS_QUOTE_FONT)quote_font_picker_open();
 if(page==SETTINGS_WALLPAPER_PREVIEW)page=SETTINGS_WALLPAPER_FIXED;
 if(page==SETTINGS_WALLPAPER_FIXED||page==SETTINGS_WALLPAPER_FOLDER||page==SETTINGS_READING_COVER||page==SETTINGS_READING_COVER_ROTATION)
     wallpaper_picker_open(&ctx,page==SETTINGS_WALLPAPER_FOLDER?WALLPAPER_PICK_ROTATION:
                                page==SETTINGS_READING_COVER?WALLPAPER_PICK_READING_COVER:
                                page==SETTINGS_READING_COVER_ROTATION?WALLPAPER_PICK_READING_ROTATION:WALLPAPER_PICK_FIXED);

 if(page==SETTINGS_TEXT_EDIT)profile_editor_open(true);
 s_page=quote?SETTINGS_TEXT_EDIT:(page==SETTINGS_RETIRED_4||page==SETTINGS_RETIRED_7||page==SETTINGS_RETIRED_15||page==SETTINGS_RETIRED_16||page==SETTINGS_RETIRED_17||page==SETTINGS_RETIRED_18)?SETTINGS_MAIN:(settings_page_t)page;
 if(home_widget_picker_page())home_widget_picker_open(s_page==SETTINGS_HOME_WIDGET_B);
 if (s_page == SETTINGS_NUTSTORE_FOLDERS) {
     cloud_use_service(CLOUD_NUTSTORE);
     if (!simulator_restore_nutstore_picker(&s_settings_nutstore_picker, folder_page < 0 ? 0 : (unsigned)folder_page))
         nutstore_folder_picker_open();
 } else if (cloud_settings_page()) {
     cloud_use_service(CLOUD_ONEDRIVE);
     if (s_page == SETTINGS_ONEDRIVE_FOLDERS) cloud_settings_browse();
 }
 if(s_page==SETTINGS_TIME_ZONE_FIXED)
     s_time_zone_draft=app_zone_offset(app_settings_time_zone(),time(NULL));
 s_year=2026;s_month=10;s_day=5;s_hour=12;s_minute=0;
 if(s_page==SETTINGS_ONLINE_UPDATE)(void)if_update_check_all();
 bool live_refresh=getenv("PICO_SIM_SETTINGS_LIVE_REFRESH")!=NULL;
 if(live_refresh||s_page==SETTINGS_WALLPAPER_PREVIEW||s_page==SETTINGS_BLE_PAGER)render(&ctx,fb);
 simulator_replay(&ctx,preview_settings_gesture,on_key,events);
 if(!live_refresh)render(&ctx,fb);
 if(font_picker_page()&&!ui_standard_font_visible(STANDARD_FONT_SETTINGS)&&!ctx.request_app&&!getenv("PICO_SIM_DEFER_FONT_NAMES")){
     ctx.consumed=ctx.pressed=ctx.released=false;
     for(int i=0;i<=font_list_rows()+1&&!s_font_names_settled;++i){
         ctx.now_ms+=400;
         (void)settings_font_preview_tick(&ctx);
     }
 }
 if(banner_picker_page()&&!ctx.request_app&&!getenv("PICO_SIM_DEFER_BANNER_THUMBS")){
     ctx.consumed=ctx.pressed=ctx.released=false;
     for(int i=0;i<BANNER_PICK_ITEMS&&s_banner_thumb_next<s_banner_image_count;++i){
         ctx.now_ms=s_banner_thumb_next_ms;
         (void)banner_picker_tick(&ctx);
     }
 }
 if (s_page == SETTINGS_NUTSTORE_FOLDERS) simulator_cloud_page = (int)s_settings_nutstore_picker.page;
 if(ctx.request_app){extern const app_desc_t app_transfer;simulator_route=ctx.request_app==&app_transfer?5:app_index_of(ctx.request_app);}
 return s_home_quote_editor&&s_page==SETTINGS_TEXT_EDIT?23:s_page;
}

int simulator_settings_geometry(int item) {
 // 首页布局、字号页几何及坚果云滚动状态。/ Root layout, font-picker geometry, and Nutstore scrolling state.
 const int values[]={SETTINGS_LIST_TOP,SETTINGS_GROUP_TOP+SETTINGS_GROUP_HEIGHT/2,SETTINGS_LIST_PAGER_Y,
                     settings_list_rows(),SETTINGS_LIST_ROW_H,settings_list_pages(),
                     font_list_top(),font_list_step(),font_list_rows(),s_cloud_scroll,cloud_scroll_limit(),
                     cloud_row_y(0),cloud_row_y(1),cloud_row_y(2),s_main_group,settings_list_page()};
 return item>=0 && item<(int)(sizeof(values)/sizeof(values[0]))?values[item]:0;
}

int simulator_settings_update_state(void){if_update_status_t status;if_update_get_status(&status);return status.state;}
int simulator_settings_update_confirmation(void){return s_online_confirm;}
int simulator_settings_update_channel(void){
    if(s_online_confirm)return s_online_channel;
    if_update_status_t status;if_update_get_status(&status);return status.channel;
}
int simulator_settings_update_offer(unsigned channel){
    if_update_status_t status;if_update_get_status(&status);
    return channel<IF_UPDATE_CHANNEL_COUNT?status.offers[channel].state:IF_UPDATE_IDLE;
}

int simulator_banner_draft(unsigned part){
 if(part==12)return ui_banner_text_y(&s_banner_draft);
 const int values[]={s_banner_draft.mode,s_banner_draft.show_date,s_banner_draft.quote_px,s_banner_draft.align,s_banner_draft.valign,s_banner_text_tab,s_banner_image_count,s_banner_image_total,banner_image_cell(0).height,s_banner_image_page,BANNER_PICK_ITEMS,s_banner_draft.show_text};
 return part<12?values[part]:0;
}
unsigned simulator_banner_slot(void){return s_banner_slot;}
const char *simulator_banner_text(void){return s_banner_draft.text;}
const char *simulator_banner_font(void){return s_banner_draft.font;}
const char *simulator_banner_image(void){return s_banner_draft.image;}

const char *simulator_banner_item(unsigned i){return i<(unsigned)s_banner_image_count?s_banner_items[i].path:"";}

const char *simulator_settings_notice(void){return s_notice;}

extern int simulator_files_count(void);extern const char *simulator_files_item(int);
int simulator_wallpaper_count(void){return wallpaper_picker_page()?simulator_files_count():0;}
const char *simulator_wallpaper_item(int i){return wallpaper_picker_page()?simulator_files_item(i):"";}
