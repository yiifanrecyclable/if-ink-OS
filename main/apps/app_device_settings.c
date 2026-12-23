/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 * Modified derivative: compact root layout and move firmware upgrade here.
 * 自定义固件修改：精简根页标题并承接固件升级；移除书架样式与对比度设置，显示分组收敛为四行。
 * IF change: Retire shelf styles and contrast; keep four display rows.
 *
 * 中文：分组设置页；网络短时对时后 PMU 持续走时，开机恢复系统时钟。
 * English: Grouped settings; temporary WiFi sync seeds the PMU, whose RTC restores time at boot.
 * 用户修订：设置首页按组翻页，坚果云说明可差分滚动。
 * User revision: page through grouped root settings; Nutstore help retains differential scrolling.
 */
#include <stdio.h>
#include <stdlib.h>
#include "esp_heap_caps.h"
#include <dirent.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>

#include "app.h"
#include "shelf_perf.h"
#include "app_cloud.h"
#include "cloud_sync.h"
#include "onedrive.h"
#include "app_content_open.h"
#include "pager_session.h"
#include "app_registry.h"
#include "app_transfer_mode.h"
#include "usb_storage.h"
#include "settings.h"
#include "time_service.h"
#include "read_pico_pmu.h"
#include "read_pico_pmu_protocol.h"
#include "read_pico_transfer.h"
#include "esp_log.h"
#include "pmu_selftest.h"
#include "esp_system.h"
#include "soc/rtc_cntl_reg.h"
#include "ttf_font.h"
#include "app_font_context.h"
#include "standard_font_install.h"
#include "ui_standard_font.h"
#include "ui_dictionary_catalog.h"
#include "ui_gesture.h"
#include "ui_kit.h"
#include "ui_text_input.h"
#include "ui_time_zone.h"
#include "ui_nav.h"
#include "ui_menu.h"
#include "ui_wallpaper.h"
#include "app_wallpaper_picker.h"
#include "ui_wallpaper_rotation.h"
#include "read_pico_search.h"
#include "book_store.h"
#include "book_index_cache.h"
#include "book_reading_stats.h"
#include "content_library.h"
#include "ui_banner.h"
#include "ui_bitmap.h"
#include "assets/firmware_logo.h"
#include "assets/onedrive_app_icon.h"
#include "assets/support_case.h"
#include "assets/support_qr.h"
#include "battery_history.h"
#include "app_content_open.h"
#include "ota_update.h"
#include "ota_online.h"
#include "esp_app_desc.h"
#include "esp_attr.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "display.h"
#include "e0470_epaper_waveform.h"
#include "pmu_selftest.h"
#include "soc/rtc_cntl_reg.h"

static void settings_firmware_label(char *label, size_t capacity) {
    snprintf(label, capacity, "v%s", esp_app_get_description()->version);
    char *beta = strstr(label, "-beta");
    if (beta && (beta[5] == '.' || beta[5] == '-')) beta[0] = beta[5] = ' ';
}

static void fit_value(char *value, int width);
static char s_notice[96];
typedef enum { SETTINGS_MAIN, SETTINGS_WIFI, SETTINGS_TIME,
               SETTINGS_TIME_EDIT, SETTINGS_RETIRED_4, SETTINGS_SYSTEM_FONT,
               SETTINGS_RETIRED_6, SETTINGS_RETIRED_7, SETTINGS_RETIRED_8,
               SETTINGS_WALLPAPER, SETTINGS_WALLPAPER_PREVIEW,
               SETTINGS_CONFIG, SETTINGS_UPGRADE, SETTINGS_BOOT,
               SETTINGS_POWER_SLEEP, SETTINGS_RETIRED_15, SETTINGS_RETIRED_16,
               SETTINGS_RETIRED_17, SETTINGS_RETIRED_18, SETTINGS_TEXT_EDIT, SETTINGS_CLOUD,
               SETTINGS_HOME_QUOTE, SETTINGS_QUOTE_FONT, SETTINGS_BATTERY = 24,
               SETTINGS_RETIRED_25, SETTINGS_IDLE_SLEEP, SETTINGS_FIRMWARE_INFO,
               SETTINGS_ONLINE_UPDATE, SETTINGS_WALLPAPER_FOLDER, SETTINGS_WALLPAPER_FIXED,
               SETTINGS_BANNER_IMAGE, SETTINGS_BANNER_BROWSER, SETTINGS_DICTIONARY = 34, SETTINGS_INPUT, SETTINGS_ONEDRIVE, SETTINGS_ONEDRIVE_FOLDERS
#ifdef IFINK_BLE_PAGER
               , SETTINGS_BLE_PAGER
#endif
               , SETTINGS_FIRMWARE_SUPPORT = 39, SETTINGS_NUTSTORE_FOLDERS, SETTINGS_READING_COVER,
                 SETTINGS_TIME_ZONE, SETTINGS_TIME_ZONE_CITY, SETTINGS_TIME_ZONE_FIXED
} settings_page_t;
static settings_page_t s_page;
static int s_font_page, s_cloud_scroll;
static bool s_standard_font_entry;
static bool s_battery_week;
static int s_battery_percent = -2;
static bool s_battery_charging;
static uint32_t s_battery_at;
static const char *const size_names[] = {UI_MSG("小"), UI_MSG("标准"), UI_MSG("大"), UI_MSG("特大")};
static const uint8_t size_values[] = {100, 120, 140, 160};
static EpdRect idle_sleep_rect(int i) {
    const int height = ui_list_row_height(false);
    return (EpdRect){36,UI_PAGE_Y(300+i*(height+12)),612,height};
}
static const uint8_t idle_sleep_minutes[]={0,1,3,5,10,30};
static const char *const idle_sleep_labels[]={UI_MSG("关闭"),UI_MSG("1分钟"),UI_MSG("3分钟"),UI_MSG("5分钟"),UI_MSG("10分钟"),UI_MSG("30分钟")};
static const char *idle_sleep_label(void){
    for(int i=0;i<6;++i)if(idle_sleep_minutes[i]==app_settings_idle_sleep_minutes())return idle_sleep_labels[i];
    return UI_MSG("5分钟");
}
static int system_size_index(void) {
    for (int i = 0; i < 4; ++i) if (app_settings_system_font_size() == size_values[i]) return i;
    return 1;
}
static EpdRect system_size_rect(int i) { return (EpdRect){58 + 156 * i,UI_PAGE_Y(250), 100, 100}; }
static bool font_picker_page(void){return s_page==SETTINGS_SYSTEM_FONT||s_page==SETTINGS_QUOTE_FONT;}
static int font_list_top(void) { return font_picker_page() ? UI_PAGE_Y(446) : UI_PAGE_Y(292); }
static int font_list_step(void) { return ui_list_row_height(false)+12; }
enum { SYSTEM_FONT_PAGER_Y = UI_NAV_TOP - 44 };
static EpdRect standard_font_entry_rect(void) {
    const int width = 470, height = 74;
    EpdRect pager = ui_nav_page_arrow_rect(-1,SYSTEM_FONT_PAGER_Y);
    return (EpdRect){(UI_LOCK_WIDTH-width)/2,pager.y-height-14,width,height};
}
static int font_list_rows(void) {
    int bottom = 1028;
    if (s_page == SETTINGS_SYSTEM_FONT)
        bottom = s_standard_font_entry ? standard_font_entry_rect().y-12 :
                                         ui_nav_page_arrow_rect(-1,SYSTEM_FONT_PAGER_Y).y;
    return ui_list_visible_rows(font_list_top(),bottom,font_list_step());
}
static EpdRect font_list_rect(int slot) { return (EpdRect){36,font_list_top()+slot*font_list_step(),612,font_list_step()-12}; }
static void system_font_picker_open(void) {
    ttf_font_picker_begin(book_store_revision(),book_index_cache_epoch());
    ttf_name_preview_revision(book_store_revision());
    s_font_page = 0;
    s_page = SETTINGS_SYSTEM_FONT;
    s_standard_font_entry = standard_font_file() != STANDARD_FONT_PRESENT;
}
static unsigned s_font_names_shown;
static bool s_font_names_settled;
static EpdRect s_font_names_dirty;
static ttf_font_item_t s_quote_system_font;
static int s_quote_font_catalog_count;
static bool s_quote_font_extra;

static bool s_scroll_drag_consumed, s_content_present_pending;
static const char cloud_folder_size_tip[] = UI_MSG("建议同步文件夹少于 700 项（含子文件夹）");
static const char cloud_recent_files_tip[] = UI_MSG("仅显示最近修改的 100 个可同步文件");
static const char *const cloud_guide[]={
            cloud_folder_size_tip,
            cloud_recent_files_tip,
            UI_MSG("坚果云单次最多返回 750 项"),
            UI_MSG("保存账号和应用密码后，选择已有的同步文件夹"),
            UI_MSG("账号为坚果云账号"),
            UI_MSG("应用密码不是账户密码，在 设置-第三方应用管理 中添加生成"),
            UI_MSG("支持md/txt/epub、PNG/JPEG图片及TTF字体，自动分类保存"),
            UI_MSG("建议使用Agent管理电脑端的该文件夹"),
            UI_MSG("obsidian端一键推送插件可联系作者获取"),
            UI_MSG("设置页「保存与恢复」功能会将本页设置一并备份")
        };
static bool s_sync_pending, s_sync_active;
static uint32_t s_time_drawn_sync;
static bool s_config_confirm, s_reset_confirm;
typedef enum { CONFIG_SAVE, CONFIG_RESTORE, CONFIG_RESET, CONFIG_ACTION_COUNT } config_action_t;
static config_action_t s_config_feedback;
static bool s_boot_pending;
static bool s_upgrade_confirm, s_local_pending, s_upgrade_restart;
static pico_ota_info_t s_local_update;
static bool s_online_pending, s_online_confirm;
static bool s_online_stats_save_failed;
static if_update_channel_t s_online_channel;
static uint32_t s_online_seen;
static if_update_status_t s_online_drawn;
static bool s_online_drawn_valid,s_online_progress_only;
static int64_t s_online_drawn_at, s_online_reboot_at;
static char s_upgrade_notice[96];
static void upgrade_open(void) {
    (void)pico_ota_inspect(PICO_OTA_UPDATE_PATH, &s_local_update);
    s_upgrade_confirm = s_local_pending = s_upgrade_restart = false;
    s_upgrade_notice[0] = 0;
    s_page = SETTINGS_UPGRADE;
}
static const char *const TAG = "device_settings";
#define SETTINGS_ROW_H (ui_list_row_height(false))
#define SETTINGS_LIST_ROW_H (SETTINGS_ROW_H + 24)
#define SETTINGS_ICON_PX 32
#define SETTINGS_ICON_INK 0x58
enum {
    SETTINGS_GROUP_TOP = UI_SUBPAGE_RULE_Y + UI_SECTION_LINE_HEIGHT + 16,
    SETTINGS_GROUP_HEIGHT = 88,
    SETTINGS_LIST_TOP = SETTINGS_GROUP_TOP + SETTINGS_GROUP_HEIGHT + 30,
    SETTINGS_LIST_PAGER_Y = UI_NAV_TOP - 44,
};
typedef enum { SETTINGS_PERSONAL, SETTINGS_DEVICE, SETTINGS_GROUP_COUNT } settings_group_t;
static settings_group_t s_main_group;
static int s_main_page;
static char s_editor[257], s_editor_notice[80];
static ui_text_input_t s_text_input;
static bool s_home_quote_editor, s_home_quote_requested, s_banner_from_home;
void app_device_settings_request_home_quote(void){s_home_quote_requested=true;}
bool app_device_settings_home_quote_requested(void){return s_home_quote_requested;}
static int s_cloud_editor;
static bool s_cloud_requested, s_onedrive_requested;
static unsigned s_cloud_settings_seen;
static int s_cloud_folder_page;
static int64_t s_cloud_settings_drawn_at;
static char s_cloud_browse_path[ONEDRIVE_PATH_MAX];
static cloud_folder_picker_t s_settings_nutstore_picker;
static bool s_cloud_browse_started;
void app_device_settings_request_onedrive_config(void){s_onedrive_requested=true;}
bool app_device_settings_onedrive_requested(void){return s_onedrive_requested;}
void app_device_settings_request_cloud_config(void){s_cloud_requested=true;}
bool app_device_settings_cloud_requested(void){return s_cloud_requested;}
static uint8_t *s_quote_preview;
static content_banner_config_t s_banner_draft;
static bool s_banner_draft_ready;
static int s_quote_px;
static bool s_quote_dragging,s_quote_preview_attempted,s_quote_committed;
static int s_banner_height_drag,s_banner_height_value,s_banner_height_row;
bool app_device_settings_quote_committed(void){return s_quote_committed;}
int app_device_settings_quote_size(void){return s_quote_px?s_quote_px:content_home_quote_size();}
static void quote_preview_clear(void){free(s_quote_preview);s_quote_preview=NULL;s_quote_preview_attempted=false;}
// 草稿只在最终保存时写NVS；字体栅格化和图片解码只在进入/松手/确认时执行。/ Only final Save writes NVS; rasterize/decode on entry, release or confirmation.
static bool banner_preview_apply(const content_banner_config_t *next,bool require_fit){
    if(!s_banner_draft_ready){strlcpy(s_notice,UI_MSG("设置读取失败，请重新进入后重试"),sizeof(s_notice));return false;}
    uint32_t days[30],day=0;bool valid=book_reading_recent_days(days,&day);s_quote_preview_attempted=true;
#ifdef PICO_HOST_SIMULATOR
    const char *sample=getenv("PICO_SIM_HOME_DAY");if(sample){unsigned long d=strtoul(sample,NULL,10);if(d>=19723&&d<50000){day=(uint32_t)d;valid=true;}}
#endif
    uint8_t *image=NULL;bool fits=false;
    if(!ui_banner_preview_config(next,day,valid,&image,&fits)){
        strlcpy(s_notice,next->mode?UI_MSG("图片无法读取，请重新选择"):UI_MSG("预览暂不可用，请重试"),sizeof(s_notice));return false;}
    if(require_fit&&!fits){free(image);strlcpy(s_notice,UI_MSG("文字超过四行或高度，请缩小字号或缩短文字"),sizeof(s_notice));return false;}
    s_banner_draft=*next;free(s_quote_preview);s_quote_preview=image;s_quote_px=next->quote_px;
    strlcpy(s_notice,fits?"":UI_MSG("当前文字超出四行或高度，请修改文字"),sizeof(s_notice));return true;
}
static bool quote_preview_prepare(int px,bool validate){content_banner_config_t next=s_banner_draft;next.quote_px=px;return banner_preview_apply(&next,validate);}
#define BANNER_TEXT_ROW_TOP 764
#define BANNER_TEXT_ROW_H 72
#define BANNER_FOOTER_TRACKING 14
static int banner_text_row_center(int i){return BANNER_TEXT_ROW_TOP+i*BANNER_TEXT_ROW_H+BANNER_TEXT_ROW_H/2;}
static EpdRect quote_alignment_rect(int i){return (EpdRect){368+72*i,banner_text_row_center(2)-28,64,56};}
static EpdRect banner_footer(int i){
    int px=ui_text_effective_px(UI_TEXT_BODY);
    int width=ui_text_fixed_width_px(px,UI_MSG("保存")),cancel_width=ui_text_fixed_width_px(px,UI_MSG("取消"));
    if(width<cancel_width)width=cancel_width;
    width+=BANNER_FOOTER_TRACKING+80;
    if(width<156)width=156;
    return (EpdRect){(i?466:218)-width/2,1070,width,56};
}
static int banner_date_y(void){return s_banner_draft.date_y==CONTENT_BANNER_DATE_AUTO?ui_banner_default_date_y(s_banner_draft.quote_px):s_banner_draft.date_y;}
static void quote_alignment_draw(uint8_t *fb,int option,bool selected){
    EpdRect r=quote_alignment_rect(option);
    if(selected)epd_fill_rect(r,UI_NAV_ACTIVE_GRAY,fb);
    else epd_draw_rect(r,0xbb,fb);
    int cx=r.x+r.width/2,cy=r.y+r.height/2;
    static const int lengths[]={40,24,32};
    for(int row=0;row<3;++row){
        int width=option==CONTENT_QUOTE_JUSTIFY?40:lengths[row];
        int x=option==CONTENT_QUOTE_LEFT?cx-20:option==CONTENT_QUOTE_RIGHT?cx+20-width:cx-width/2;
        epd_fill_rect((EpdRect){x,cy-16+row*14,width,4},selected?UI_GRAY_WHITE:0x38,fb);
    }
}
static int quote_slider_size(int x){
    if(x<72)x=72;
    if(x>612)x=612;
    return CONTENT_QUOTE_SIZE_MIN+2*(((x-72)*36+270)/540);
}
static app_redraw_t quote_slider_gesture(const ui_gesture_event_t *ev,bool *handled){
    bool hit=s_page==SETTINGS_QUOTE_FONT&&ui_rect_hit((EpdRect){36,268,612,64},ev->x0,ev->y0);
    *handled=s_quote_dragging||hit;if(!*handled)return APP_REDRAW_NONE;
    if(ev->type==UI_GESTURE_CANCEL){s_quote_dragging=false;s_quote_px=s_banner_draft.quote_px;return APP_REDRAW_AREA;}
    if(ev->type==UI_GESTURE_PRESS)s_quote_dragging=true;
    if(ev->type==UI_GESTURE_PRESS||ev->type==UI_GESTURE_MOVE){s_quote_px=quote_slider_size(ev->x);return APP_REDRAW_AREA;}
    if(ev->type==UI_GESTURE_LONG_PRESS)return APP_REDRAW_NONE;
    bool release=ev->type==UI_GESTURE_TAP||ev->type==UI_GESTURE_SWIPE_L||ev->type==UI_GESTURE_SWIPE_R||ev->type==UI_GESTURE_SWIPE_U||ev->type==UI_GESTURE_SWIPE_D;
    if(!release)return APP_REDRAW_NONE;
    s_quote_dragging=false;content_banner_config_t next=s_banner_draft;next.quote_px=quote_slider_size(ev->x);
    if(!banner_preview_apply(&next,true))s_quote_px=s_banner_draft.quote_px;
    return APP_REDRAW_PAGE;
}

static const char *system_font_label(const char *path) {
    if (!path || !path[0]) return UI_MSG("思源黑体");
    const char *name = strrchr(path, '/');
    name = name ? name + 1 : path;
    static char stem[TTF_FONT_NAME_MAX];
    ui_snprintf(stem, sizeof(stem), "%s", name);
    size_t len = strlen(stem);
    if (len >= 4 && !strcasecmp(stem + len - 4, ".ttf")) stem[len - 4] = 0;
    if (!strcasecmp(stem, "Hei")) return UI_MSG("思源黑体（TF 卡）");
    return ttf_font_localized_name(stem);
}
static const char *quote_system_font_path(void){
    const char *path=ttf_font_path();
    return ttf_font_path_is_builtin(path)?"":path;
}
static const char *quote_font_label(const char *path){
    return path[0]?system_font_label(path):UI_MSG("思源黑体（内建）");
}
static int quote_font_catalog_index(const char *path){
    for(int i=0;i<s_quote_font_catalog_count;++i){
        const ttf_font_item_t *item=ttf_font_item(i);
        if(item&&!strcmp(path,item->path))return i;
    }
    return -1;
}
static void quote_font_select_page(const char *system_path){
    strlcpy(s_quote_system_font.path,system_path,sizeof(s_quote_system_font.path));
    s_quote_font_extra=quote_font_catalog_index(system_path)<0;
    const char *selected=s_banner_draft.font[0]?s_banner_draft.font:s_quote_system_font.path;
    int index=quote_font_catalog_index(selected);
    s_font_page=index<0?0:(index+(int)s_quote_font_extra)/font_list_rows();
    ttf_name_preview_pause();
}
static void quote_font_picker_open(void){
    s_page=SETTINGS_QUOTE_FONT;
    s_notice[0]=0;
    ttf_name_preview_revision(book_store_revision());
    s_quote_font_catalog_count=ttf_font_scan();
    quote_font_select_page(quote_system_font_path());
}
static int font_list_count(void){
    if(s_page==SETTINGS_QUOTE_FONT)return s_quote_font_catalog_count+(int)s_quote_font_extra;
    return ttf_font_picker_count(TTF_COVERAGE_CHINESE)+1;
}
static int font_list_pages(void){
    int count=font_list_count();
    return count>0?1+(count-1)/font_list_rows():1;
}
static const ttf_font_item_t *font_list_item(int index){
    if(s_page==SETTINGS_QUOTE_FONT){
        if(s_quote_font_extra&&index==0)return s_quote_system_font.path[0]?&s_quote_system_font:NULL;
        return ttf_font_item(index-(int)s_quote_font_extra);
    }
    return ttf_font_picker_item(index-1,TTF_COVERAGE_CHINESE);
}
static const char *font_list_selected(void){
    if(s_page!=SETTINGS_QUOTE_FONT)return app_font_system_choice();
    return s_banner_draft.font[0]?s_banner_draft.font:s_quote_system_font.path;
}
static bool font_list_turn(int direction){
    int next=s_font_page+direction;
    if(next<0||next>=font_list_pages())return false;
    ttf_name_preview_pause();
    s_font_page=next;
    return true;
}
static EpdRect system_font_name_rect(EpdRect box) {
    return (EpdRect){60,box.y,box.width-102,box.height};
}
static app_redraw_t settings_font_preview_tick(app_ctx_t *ctx) {
    if (s_font_names_settled ||
        !ttf_name_preview_idle(ctx->now_ms,ctx->consumed||ctx->pressed||ctx->released||
                               (ctx->touch&&ctx->touch->touched))) return APP_REDRAW_NONE;
    int rows = font_list_rows(), first = s_font_page * rows, px = ui_text_effective_px(26);
    int count=font_list_count();
    for (int slot = 0; slot < rows && first+slot<count; ++slot) {
        const ttf_font_item_t *item = font_list_item(first+slot);
        if (item && !ttf_name_preview_request(item,ui_message(system_font_label(item->path)),px,
                                               system_font_name_rect(font_list_rect(slot)).width))
            return APP_REDRAW_NONE;
    }
    s_font_names_settled = true;
    const char *selected = font_list_selected();
    s_font_names_dirty = (EpdRect){0};
    for (int slot = 0; slot < rows && first+slot<count; ++slot) {
        const ttf_font_item_t *item = font_list_item(first+slot);
        if (!item || (s_font_names_shown & (1u << slot))) continue;
        EpdRect area = system_font_name_rect(font_list_rect(slot));
        if (ttf_name_preview_draw(ctx->fb,item,ui_message(system_font_label(item->path)),px,area,
                                  strcmp(selected,item->path)?UI_GRAY_WHITE:0xe0,true)) {
            s_font_names_shown |= 1u << slot;
            s_font_names_dirty = ui_rect_union(s_font_names_dirty,area);
        }
    }
    return s_font_names_dirty.width ? APP_REDRAW_AREA : APP_REDRAW_NONE;
}
static int s_year, s_month, s_day, s_hour, s_minute;
static bool s_status_notice_only;
static bool wallpaper_picker_page(void){return s_page==SETTINGS_WALLPAPER_FIXED||s_page==SETTINGS_WALLPAPER_FOLDER||s_page==SETTINGS_READING_COVER;}
static void wallpaper_picker_open(app_ctx_t *ctx,wallpaper_picker_t mode){
    app_files_wallpaper_open(ctx,mode);
    static const settings_page_t pages[]={SETTINGS_WALLPAPER_FIXED,SETTINGS_WALLPAPER_FOLDER,SETTINGS_READING_COVER};
    s_page=pages[mode];s_notice[0]=0;
}
static app_redraw_t wallpaper_picker_result(app_redraw_t result){if(app_files_wallpaper_finished()){app_files_wallpaper_close();s_page=SETTINGS_WALLPAPER;return APP_REDRAW_PAGE;}return result;}


static void profile_editor_open(bool signature) {
    s_home_quote_editor=false;
    s_cloud_editor=0; s_editor_notice[0]=0;
    ui_snprintf(s_editor,sizeof(s_editor),"%s",signature?app_settings_status_signature():"");
    ui_text_input_open(&s_text_input,s_editor,96,true,false,UI_INPUT_CHINESE);
    s_page=SETTINGS_TEXT_EDIT;
}
static void home_quote_editor_open(void) {
    profile_editor_open(false); s_home_quote_editor=true;
    strlcpy(s_editor,s_banner_draft.text,sizeof(s_editor));
    ui_text_input_open(&s_text_input,s_editor,CONTENT_HOME_QUOTE_BYTES,true,false,UI_INPUT_CHINESE);s_text_input.max_lines=4;
}
static settings_page_t editor_return_page(void){return s_cloud_editor?SETTINGS_CLOUD:SETTINGS_MAIN;}
static void cloud_editor_open(int field) {
    cloud_config_t cfg;
    if(cloud_config_load_checked(&cfg)!=ESP_OK){strlcpy(s_notice,UI_MSG("设置读取失败，请重试"),sizeof(s_notice));return;}
    profile_editor_open(false); s_cloud_editor=field;
    ui_snprintf(s_editor,sizeof(s_editor),"%s",field==2?cfg.account:"");
    memset(cfg.password,0,sizeof(cfg.password));
    ui_text_input_open(&s_text_input,s_editor,field==2?129:257,false,field==3,UI_INPUT_ENGLISH);
}

static int days_in_month(int year, int month) {
    static const int days[] = {31,28,31,30,31,30,31,31,30,31,30,31};
    if (month == 2 && (year % 4 == 0 && (year % 100 != 0 || year % 400 == 0))) return 29;
    return days[month - 1];
}

// 编辑器按选定时区接受公历日期。/ The editor accepts civil dates in the selected zone.
static int64_t civil_days(int year, int month, int day) {
    year -= month <= 2;
    int era = year / 400;
    int yoe = year - era * 400;
    int doy = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
    int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return (int64_t)era * 146097 + doe - 719468;
}

static int s_time_edit_offset;

static int64_t time_editor_wall(void) {
    return civil_days(s_year, s_month, s_day) * 86400 + s_hour * 3600 + s_minute * 60;
}

static void time_open(void) {
    time_t now = time(NULL);
    if (now < 1704067200) {
        const pmu_snapshot_t *pmu = read_pico_pmu_get();
        if (pmu && pmu->time_synced && pmu->unix_sec >= 1704067200) now = pmu->unix_sec;
    }
    const app_time_zone_t zone = app_settings_time_zone();
    s_time_edit_offset = app_zone_offset(zone, now);
    struct tm date;
    if (now < 1704067200 || !app_zone_localtime(zone, now, &date)) {
        char month[4] = "Jan"; int day = 1, year = 2024;
        if (sscanf(__DATE__, "%3s %d %d", month, &day, &year) != 3) {
            strcpy(month, "Jan"); day = 1; year = 2024;
        }
        static const char *const months[] = {"Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec"};
        int m = 1; while (m < 12 && strcmp(month, months[m - 1])) ++m;
        s_year = year; s_month = m; s_day = day; s_hour = s_minute = 0;
    } else {
        s_year = date.tm_year + 1900; s_month = date.tm_mon + 1; s_day = date.tm_mday;
        s_hour = date.tm_hour; s_minute = date.tm_min;
    }
    s_notice[0] = 0;
    s_page = SETTINGS_TIME_EDIT;
}

static void time_adjust(int field, int step) {
    if (field == 0) s_year = s_year + step > 2099 ? 2024 : s_year + step < 2024 ? 2099 : s_year + step;
    if (field == 1) s_month = s_month + step > 12 ? 1 : s_month + step < 1 ? 12 : s_month + step;
    if (field == 2) s_day = s_day + step > days_in_month(s_year, s_month) ? 1 :
                            s_day + step < 1 ? days_in_month(s_year, s_month) : s_day + step;
    if (field == 3) s_hour = (s_hour + step + 24) % 24;
    if (field == 4) s_minute = (s_minute + step + 60) % 60;
    if (s_day > days_in_month(s_year, s_month)) s_day = days_in_month(s_year, s_month);
}

static bool time_save(void) {
    time_t epoch;
    if (!app_zone_to_utc(app_settings_time_zone(), time_editor_wall(), s_time_edit_offset, &epoch)) {
        strlcpy(s_notice, UI_MSG("该时间因夏令时切换而不存在"), sizeof(s_notice));
        return false;
    }
    if (epoch < 1704067200 || epoch > 4102444799LL) {
        strlcpy(s_notice, UI_MSG("日期或时间超出范围"), sizeof(s_notice));
        return false;
    }
    struct timeval tv = {.tv_sec = (time_t)epoch, .tv_usec = 0};
    if (settimeofday(&tv, NULL)) return false;
    uint8_t payload[4] = {(uint8_t)epoch, (uint8_t)(epoch >> 8),
                          (uint8_t)(epoch >> 16), (uint8_t)(epoch >> 24)};
    esp_err_t err = read_pico_pmu_cmd(PMU_CMD_TIME_SYNC, payload, sizeof(payload));
    if (err == ESP_OK) err = read_pico_pmu_cmd(PMU_CMD_TIME_GET, NULL, 0);
    const pmu_snapshot_t *pmu = read_pico_pmu_get();
    if (err != ESP_OK || !pmu || !pmu->time_synced) {
        ui_snprintf(s_notice, sizeof(s_notice), UI_MSG("系统时间已设置，PMU 同步失败"));
        return false;
    }
    ui_snprintf(s_notice, sizeof(s_notice), UI_MSG("时间已保存，并同步到电源管理芯片"));
    s_page = SETTINGS_TIME;
    return true;
}

// 白底信息区只用水平分隔，不再接受圆角或边框参数。
// White information regions use horizontal dividers, without radius/border parameters.
static void settings_region(uint8_t *fb, EpdRect rect) {
    epd_fill_rect(rect,UI_GRAY_WHITE,fb);
    epd_fill_rect((EpdRect){rect.x,rect.y+rect.height,rect.width,2},UI_GRAY_ITEM_LINE,fb);
}
static void settings_option(uint8_t *fb,EpdRect rect,bool selected) {
    epd_fill_rect(rect,selected?0xe0:UI_GRAY_WHITE,fb);
    epd_fill_rect((EpdRect){rect.x,rect.y+rect.height,rect.width,2},UI_GRAY_ITEM_LINE,fb);
}
static void settings_divider(uint8_t *fb, int y, int x, int width) {
    epd_fill_rect((EpdRect){x, y, width, UI_SECTION_LINE_HEIGHT}, UI_GRAY_SECTION_LINE, fb);
}
static void row(uint8_t *fb, int y, const char *label, const char *value) {
    ui_text_vc(fb, 54, y+SETTINGS_ROW_H/2, UI_TEXT_BODY, label, EPD_DRAW_ALIGN_LEFT, false);
    ui_text_vc(fb, 627, y+SETTINGS_ROW_H/2, UI_TEXT_CAPTION, value, EPD_DRAW_ALIGN_RIGHT, false);
    epd_fill_rect((EpdRect){36,y+SETTINGS_ROW_H,612,2},UI_GRAY_ITEM_LINE,fb);
}
static void section(uint8_t *fb, int y, const char *title) {
    ui_text(fb, 40, y, UI_TEXT_TITLE, title, EPD_DRAW_ALIGN_LEFT, false);
}

/* ---- 设置子页标题 / Settings sub-page headers ---- */

static bool settings_close_hit(const ui_gesture_event_t *ev){
    return ui_nav_subpage_close_hit(ev);
}
static void back_header(uint8_t *fb, const char *title) {
    ui_nav_subpage_header(fb, title, ui_text_effective_px(34));
}

static bool settings_tapped(EpdRect rect,const ui_gesture_event_t *ev);

static app_time_zone_region_t s_time_zone_region;
static unsigned s_time_zone_page;
static int s_time_zone_draft;
enum { TIME_ZONE_LIST_TOP = 188, TIME_ZONE_LIST_STEP = 104, TIME_ZONE_LIST_ROWS = 8,
       TIME_ZONE_PAGER_Y = UI_NAV_TOP - 48 };
static EpdRect time_zone_row_rect(unsigned row) {
    return (EpdRect){36, TIME_ZONE_LIST_TOP + row * TIME_ZONE_LIST_STEP, 612, TIME_ZONE_LIST_STEP - 2};
}

static unsigned time_zone_pages(void) {
    return (app_zone_city_count(s_time_zone_region) + TIME_ZONE_LIST_ROWS - 1) / TIME_ZONE_LIST_ROWS;
}

static app_redraw_t time_zone_turn(int direction) {
    int next = (int)s_time_zone_page + direction;
    if (next < 0 || (unsigned)next >= time_zone_pages()) return APP_REDRAW_NONE;
    s_time_zone_page = (unsigned)next;
    return APP_REDRAW_PAGE;
}

static EpdRect time_zone_adjust_rect(unsigned index) {
    return (EpdRect){36 + (index % 2) * 312, 540 + (index / 2) * 96, 300, 72};
}

static EpdRect time_zone_save_rect(void) {
    return (EpdRect){36, UI_NAV_TOP - 122, 612, 76};
}

static void time_zone_draw(uint8_t *fb) {
    const app_time_zone_t selected = app_settings_time_zone();
    if (s_page == SETTINGS_TIME_ZONE_FIXED) {
        back_header(fb, UI_MSG("固定 UTC 偏移"));
        char offset[16];
        app_zone_format_offset(s_time_zone_draft, offset, sizeof(offset));
        ui_text_vc(fb, UI_LOCK_WIDTH / 2, 378, UI_TEXT_TITLE, offset, EPD_DRAW_ALIGN_CENTER, false);
        static const char *const adjustments[] = {
            UI_MSG("−1 小时"), UI_MSG("+1 小时"), UI_MSG("−15 分钟"), UI_MSG("+15 分钟"),
        };
        for (unsigned i = 0; i < 4; ++i)
            ui_draw_button(fb, time_zone_adjust_rect(i), adjustments[i], false);
        ui_draw_button(fb, time_zone_save_rect(), UI_MSG("保存"), false);
    } else {
        bool cities = s_page == SETTINGS_TIME_ZONE_CITY;
        back_header(fb, cities ? ui_time_zone_region_name(s_time_zone_region) : UI_MSG("时区"));
        unsigned first = cities ? s_time_zone_page * TIME_ZONE_LIST_ROWS : 0;
        unsigned count = cities ? app_zone_city_count(s_time_zone_region) : APP_ZONE_REGION_COUNT + 1;
        time_t now = time(NULL);
        for (unsigned i = first; i < count && i - first < TIME_ZONE_LIST_ROWS; ++i) {
            EpdRect rect = time_zone_row_rect(i - first);
            if (cities) {
                const app_time_zone_t zone = app_zone_city_at(s_time_zone_region, i);
                ui_time_zone_draw_city(fb, rect, zone, selected, now);
            } else {
                ui_time_zone_draw_link(fb, rect, i < APP_ZONE_REGION_COUNT ?
                                       ui_time_zone_region_name((app_time_zone_region_t)i) : UI_MSG("固定 UTC 偏移"));
            }
        }
        if (cities) ui_nav_draw_page_arrows(fb, TIME_ZONE_PAGER_Y, s_time_zone_page,
                                            time_zone_pages(), ui_text_effective_px(UI_TEXT_CAPTION));
    }
    ui_nav_draw(fb, 3);
}

static bool time_zone_page(void) {
    return s_page == SETTINGS_TIME_ZONE || s_page == SETTINGS_TIME_ZONE_CITY ||
           s_page == SETTINGS_TIME_ZONE_FIXED;
}

static app_redraw_t time_zone_choose(app_ctx_t *ctx, app_time_zone_t zone) {
    if (app_settings_set_time_zone(zone) != ESP_OK) {
        (void)app_settings_take_save_error();
        ui_nav_notice_show(UI_MSG("保存失败，请重试"), ctx->now_ms);
    } else {
        s_notice[0] = 0;
        s_page = SETTINGS_TIME;
    }
    return APP_REDRAW_PAGE;
}

static app_redraw_t time_zone_tap(app_ctx_t *ctx, const ui_gesture_event_t *ev) {
    if (ui_nav_subpage_close_hit(ev)) {
        s_page = s_page == SETTINGS_TIME_ZONE ? SETTINGS_TIME : SETTINGS_TIME_ZONE;
        return APP_REDRAW_PAGE;
    }
    if (s_page == SETTINGS_TIME_ZONE_FIXED) {
        static const int steps[] = {-60, 60, -15, 15};
        for (unsigned i = 0; i < 4; ++i) {
            if (!settings_tapped(time_zone_adjust_rect(i), ev)) continue;
            int next = s_time_zone_draft + steps[i];
            if (next < APP_ZONE_FIXED_MIN) next = APP_ZONE_FIXED_MIN;
            if (next > APP_ZONE_FIXED_MAX) next = APP_ZONE_FIXED_MAX;
            if (next == s_time_zone_draft) return APP_REDRAW_NONE;
            s_time_zone_draft = next;
            return APP_REDRAW_PAGE;
        }
        app_time_zone_t zone;
        if (settings_tapped(time_zone_save_rect(), ev) && app_zone_make_fixed(s_time_zone_draft, &zone))
            return time_zone_choose(ctx, zone);
        return APP_REDRAW_NONE;
    }
    if (s_page == SETTINGS_TIME_ZONE_CITY) {
        for (int direction = -1; direction <= 1; direction += 2)
            if (settings_tapped(ui_nav_page_arrow_rect(direction, TIME_ZONE_PAGER_Y), ev))
                return time_zone_turn(direction);
        const unsigned first = s_time_zone_page * TIME_ZONE_LIST_ROWS;
        const unsigned count = app_zone_city_count(s_time_zone_region);
        for (unsigned i = first; i < count && i - first < TIME_ZONE_LIST_ROWS; ++i)
            if (settings_tapped(time_zone_row_rect(i - first), ev))
                return time_zone_choose(ctx, app_zone_city_at(s_time_zone_region, i));
        return APP_REDRAW_NONE;
    }
    for (unsigned i = 0; i < APP_ZONE_REGION_COUNT; ++i) {
        if (!settings_tapped(time_zone_row_rect(i), ev)) continue;
        s_time_zone_region = (app_time_zone_region_t)i;
        s_time_zone_page = 0;
        unsigned count = app_zone_city_count(s_time_zone_region);
        for (unsigned row = 0; row < count; ++row) {
            if (app_zone_city_at(s_time_zone_region, row) != app_settings_time_zone()) continue;
            s_time_zone_page = row / TIME_ZONE_LIST_ROWS;
            break;
        }
        s_page = SETTINGS_TIME_ZONE_CITY;
        return APP_REDRAW_PAGE;
    }
    if (!settings_tapped(time_zone_row_rect(APP_ZONE_REGION_COUNT), ev)) return APP_REDRAW_NONE;
    const int offset = app_zone_offset(app_settings_time_zone(), time(NULL));
    s_time_zone_draft = offset / APP_ZONE_FIXED_STEP * APP_ZONE_FIXED_STEP;
    s_page = SETTINGS_TIME_ZONE_FIXED;
    return APP_REDRAW_PAGE;
}

typedef enum { TIME_SYNC, TIME_MANUAL, TIME_ACTION_COUNT } time_action_t;
enum { TIME_LABEL_INSET = 18 };
static const EpdRect time_zone_row = {36,620,612,100};
static EpdRect time_action_rect(time_action_t action) {
    return (EpdRect){36 + action * 318,398,294,80};
}

static const struct {
    app_status_date_t choice;
    const char *label;
} status_date_options[] = {
    {APP_STATUS_DATE_HIDDEN, UI_MSG("不显示")},
    {APP_STATUS_DATE_MONTH_DAY, "11-12"},
    {APP_STATUS_DATE_ISO, "2026-11-12"},
    {APP_STATUS_DATE_SHORT_YEAR, "26-11-12"},
    {APP_STATUS_DATE_MONTH_ABBR, "Nov.12"},
};
enum {
    STATUS_DATE_OPTIONS = sizeof(status_date_options) / sizeof(*status_date_options),
    STATUS_DATE_COLUMNS = 3, STATUS_DATE_GAP = 14, STATUS_DATE_PADDING = 24,
    STATUS_DATE_TOP = 830, STATUS_DATE_HEIGHT = 68, STATUS_DATE_ROW_GAP = 16,
};

static int status_date_chip_size(int *width) {
    const int max_width = (612 - (STATUS_DATE_COLUMNS - 1) * STATUS_DATE_GAP) / STATUS_DATE_COLUMNS;
    int px = ui_text_effective_px(UI_TEXT_CAPTION);
    for (unsigned i = 0; i < STATUS_DATE_OPTIONS; ++i) {
        int fit = ui_text_fit_px(UI_TEXT_CAPTION, status_date_options[i].label,
                                 max_width - STATUS_DATE_PADDING, STATUS_DATE_HEIGHT - 12);
        if (fit < px) px = fit;
    }
    *width = 0;
    for (unsigned i = 0; i < STATUS_DATE_OPTIONS; ++i) {
        int need = ui_text_fixed_width_px(px, status_date_options[i].label) + STATUS_DATE_PADDING;
        if (need > *width) *width = need;
    }
    return px;
}

static EpdRect status_date_chip_rect(unsigned index, int width) {
    const int row = (int)index / STATUS_DATE_COLUMNS;
    int columns = STATUS_DATE_OPTIONS - row * STATUS_DATE_COLUMNS;
    if (columns > STATUS_DATE_COLUMNS) columns = STATUS_DATE_COLUMNS;
    const int start = (UI_LOCK_WIDTH - columns * width - (columns - 1) * STATUS_DATE_GAP) / 2;
    return (EpdRect){start + (index % STATUS_DATE_COLUMNS) * (width + STATUS_DATE_GAP),
                     STATUS_DATE_TOP + row * (STATUS_DATE_HEIGHT + STATUS_DATE_ROW_GAP),
                     width, STATUS_DATE_HEIGHT};
}

static void draw_status_date_options(uint8_t *fb) {
    ui_text_vc(fb, time_zone_row.x + TIME_LABEL_INSET, 788, UI_TEXT_BODY,
               UI_MSG("状态栏日期"), EPD_DRAW_ALIGN_LEFT, false);
    int width;
    const int px = status_date_chip_size(&width);
    const app_status_date_t current = app_settings_status_date();
    for (unsigned i = 0; i < STATUS_DATE_OPTIONS; ++i) {
        EpdRect rect = status_date_chip_rect(i, width);
        bool selected = current == status_date_options[i].choice;
        if (selected) ui_fill_round_rect(fb, rect, rect.height / 2, UI_GRAY_BLACK);
        else ui_draw_round_rect(fb, rect, rect.height / 2, UI_GRAY_BLACK);
        ui_text_fixed_vc(fb, rect.x + rect.width / 2, rect.y + rect.height / 2,
                         px, status_date_options[i].label, EPD_DRAW_ALIGN_CENTER, selected);
    }
}

static void draw_time_link(uint8_t *fb, EpdRect rect, const char *label, const char *value) {
    const int center = rect.y + rect.height / 2;
    const int right = rect.x + rect.width;
    ui_text_vc(fb, rect.x + TIME_LABEL_INSET, center, UI_TEXT_BODY, label, EPD_DRAW_ALIGN_LEFT, false);
    int px = ui_text_fit_px(UI_TEXT_CAPTION, value, 352, rect.height - 12);
    ui_text_fixed_vc(fb, right - 53, center, px, value, EPD_DRAW_ALIGN_RIGHT, false);
    ui_draw_icon(fb, right - 21, center, 22, UI_ICON_CHEVRON_RIGHT, UI_GRAY_BLACK);
}

static void draw_time_settings(uint8_t *fb) {
    back_header(fb, UI_MSG("日期与时间"));
    const time_t now = time(NULL);
    const app_time_zone_t zone = app_settings_time_zone();

    char clock[12] = "--:--";
    char date[32] = "";
    struct tm local;
    if (now >= 1704067200 && app_zone_localtime(zone, now, &local)) {
        strftime(clock, sizeof(clock), "%H:%M", &local);
        strftime(date, sizeof(date), "%Y-%m-%d", &local);
    }
    const int center = UI_LOCK_WIDTH / 2;
    ui_text_vc(fb, center, 199, UI_TEXT_CAPTION, UI_MSG("当前时间"), EPD_DRAW_ALIGN_CENTER, false);
    ui_text_fixed_vc(fb, center, 269, 2 * ui_text_effective_px(UI_TEXT_TITLE),
                     clock, EPD_DRAW_ALIGN_CENTER, false);
    ui_text_vc(fb, center, 346, UI_TEXT_BODY, date[0] ? date : UI_MSG("未设置"),
               EPD_DRAW_ALIGN_CENTER, false);

    const char *const labels[] = {UI_MSG("联网对时"), UI_MSG("手动设置")};
    int button_px = ui_text_fit_px(UI_TEXT_BODY, labels[TIME_SYNC], 270, 64);
    int manual_px = ui_text_fit_px(UI_TEXT_BODY, labels[TIME_MANUAL], 270, 64);
    if (manual_px < button_px) button_px = manual_px;
    for (time_action_t action = TIME_SYNC; action < TIME_ACTION_COUNT; ++action) {
        EpdRect rect = time_action_rect(action);
        ui_draw_round_rect(fb, rect, UI_BTN_RADIUS, UI_GRAY_BLACK);
        ui_text_fixed_vc(fb, rect.x + rect.width / 2, rect.y + rect.height / 2,
                         button_px, labels[action], EPD_DRAW_ALIGN_CENTER, false);
    }

    const time_t last = s_time_drawn_sync = app_time_service_last_sync();
    char detail[112];
    if (last) {
        char synced[64];
        app_settings_format_status_clock_with_date(last, synced, sizeof(synced));
        ui_snprintf(detail, sizeof(detail), UI_MSG("上次联网校时 %s"), synced);
    } else strlcpy(detail, UI_MSG("尚未联网校时"), sizeof(detail));
    ui_text_fixed_vc_gray(fb, center, 512, ui_text_fit_px(UI_TEXT_CAPTION, detail, 612, 40),
                          detail, EPD_DRAW_ALIGN_CENTER, 5, UI_INK_WHITE);
    if (s_notice[0])
        ui_text_fixed_vc(fb, center, 560, ui_text_fit_px(UI_TEXT_CAPTION, s_notice, 612, 40),
                         s_notice, EPD_DRAW_ALIGN_CENTER, false);

    settings_divider(fb, 600, 36, 612);
    char zone_label[96];
    ui_time_zone_label(zone, now, zone_label, sizeof(zone_label));
    draw_time_link(fb, time_zone_row, UI_MSG("时区"), zone_label);
    settings_divider(fb, 739, 36, 612);

    draw_status_date_options(fb);
    ui_nav_draw(fb, 3);
}

#ifdef IFINK_BLE_PAGER
#include "ble_pager_settings.h"
bool app_device_settings_bluetooth_visible(void) { return s_page == SETTINGS_BLE_PAGER; }
#endif

typedef enum {
    SETTING_TEXT, SETTING_LANGUAGE, SETTING_SIGNATURE, SETTING_WALLPAPER,
    SETTING_BANNER, SETTING_WIFI, SETTING_CLOUD, SETTING_TIME, SETTING_HOME_REFRESH,
    SETTING_SLEEP, SETTING_BATTERY, SETTING_FIRMWARE, SETTING_BACKUP, SETTING_BOOT, SETTING_DICTIONARY, SETTING_INPUT, SETTING_ONEDRIVE,
#ifdef IFINK_BLE_PAGER
    SETTING_BLE_PAGER,
#endif
} setting_id_t;

typedef struct {
    setting_id_t id;
    ui_icon_t icon;
    const char *label, *value;
} setting_item_t;

static const setting_item_t personal_settings[] = {
    {SETTING_TEXT, UI_ICON_CASE_SENSITIVE, UI_MSG("系统文字"), NULL},
    {SETTING_LANGUAGE, UI_ICON_LANGUAGES, UI_MSG("系统语言"), NULL},
    {SETTING_SIGNATURE, UI_ICON_SIGNATURE, UI_MSG("状态栏签名"), NULL},
    {SETTING_WALLPAPER, UI_ICON_IMAGE, UI_MSG("锁屏壁纸"), UI_MSG("选择  ›")},
    {SETTING_BANNER, UI_ICON_PANEL_TOP, UI_MSG("首页横幅"), UI_MSG("编辑  ›")},
    {SETTING_WIFI, UI_ICON_WIFI, "WiFi", NULL},
#ifdef IFINK_BLE_PAGER
    {SETTING_BLE_PAGER, UI_ICON_KEYBOARD, UI_MSG("蓝牙翻页器"), UI_MSG("设置  ›")},
#endif
    {SETTING_CLOUD, UI_ICON_NUTSTORE, UI_MSG("坚果云同步"), NULL},
    {SETTING_ONEDRIVE, UI_ICON_FOLDER, "OneDrive", NULL},
};

static const setting_item_t device_settings[] = {
    {SETTING_TIME, UI_ICON_CLOCK, UI_MSG("日期与时间"), UI_MSG("设置  ›")},
    {SETTING_INPUT, UI_ICON_KEYBOARD, UI_MSG("输入法"), UI_MSG("设置  ›")},
    {SETTING_DICTIONARY, UI_ICON_BOOK_A, UI_MSG("离线词典"), UI_MSG("设置  ›")},
    {SETTING_HOME_REFRESH, UI_ICON_REFRESH_CW, UI_MSG("首页强刷"), NULL},
    {SETTING_SLEEP, UI_ICON_POWER, UI_MSG("关机与休眠"), NULL},
    {SETTING_BATTERY, UI_ICON_BATTERY_MEDIUM, UI_MSG("电池管理"), UI_MSG("查看  ›")},
    {SETTING_FIRMWARE, UI_ICON_SETTINGS, UI_MSG("固件信息"), NULL},
    {SETTING_BACKUP, UI_ICON_COPY, UI_MSG("保存与恢复"), UI_MSG("配置  ›")},
    {SETTING_BOOT, UI_ICON_CPU, UI_MSG("BOOT 刷机"), UI_MSG("电脑刷机  ›")},
};

static const struct {
    const setting_item_t *items;
    int count;
    const char *label;
} settings_groups[SETTINGS_GROUP_COUNT] = {
    [SETTINGS_PERSONAL] = {personal_settings, sizeof(personal_settings) / sizeof(personal_settings[0]),
                           UI_MSG("个性化与连接")},
    [SETTINGS_DEVICE] = {device_settings, sizeof(device_settings) / sizeof(device_settings[0]),
                         UI_MSG("系统与设备")},
};

static int settings_list_rows(void) {
    int footer_top = ui_nav_page_arrow_rect(-1, SETTINGS_LIST_PAGER_Y).y;
    return ui_list_visible_rows(SETTINGS_LIST_TOP, footer_top - 12, SETTINGS_LIST_ROW_H);
}

static int settings_list_pages(void) {
    return 1 + (settings_groups[s_main_group].count - 1) / settings_list_rows();
}

static int settings_list_page(void) {
    int pages = settings_list_pages();
    return s_main_page < pages ? s_main_page : pages - 1;
}

static EpdRect settings_group_rect(settings_group_t group) {
    int width = (UI_LOCK_WIDTH - 72) / 2;
    return (EpdRect){36 + group * width, SETTINGS_GROUP_TOP, width, SETTINGS_GROUP_HEIGHT};
}

static EpdRect settings_list_row_rect(int row, int height) {
    return (EpdRect){36, SETTINGS_LIST_TOP + row * height, UI_LOCK_WIDTH - 72, height};
}

static void fit_value(char *value, int width) {
    while (*value && ttf_text_width_px(ui_text_effective_px(20), value) > width) {
        size_t n = strlen(value) - 1;
        while (n && ((unsigned char)value[n] & 0xc0) == 0x80) --n;
        value[n] = 0;
    }
}

static const char *settings_item_value(const setting_item_t *item, const char *version,
                                       char *label, size_t capacity) {
    switch (item->id) {
    case SETTING_TEXT:
        ui_snprintf(label, capacity, "%s · %s  ›", ui_message(size_names[system_size_index()]),
                    ui_message(system_font_label(app_font_system_choice())));
        break;
    case SETTING_LANGUAGE:
        return app_settings_language() == APP_LANGUAGE_EN ? "English" : "中文";
    case SETTING_SIGNATURE: {
        const char *signature = app_settings_status_signature();
        ui_snprintf(label, capacity, "%s  ›", *signature ? signature : ui_message(UI_MSG("未设置")));
        break;
    }
    case SETTING_WIFI: {
        char ssid[33] = {0};
        bool saved = false;
        (void)read_pico_transfer_get_saved_wifi(ssid, &saved);
        ui_snprintf(label, capacity, "%s  ›", saved ? ssid : ui_message(UI_MSG("未配置")));
        break;
    }
    case SETTING_ONEDRIVE:
        return onedrive_linked() ? UI_MSG("已配置  ›") : UI_MSG("未配置  ›");
    case SETTING_CLOUD: {
        cloud_config_t cloud;
        cloud_config_load(&cloud);
        bool ready = cloud_config_valid(&cloud, true);
        memset(cloud.password, 0, sizeof(cloud.password));
        return ready ? UI_MSG("已配置  ›") : UI_MSG("未配置  ›");
    }
    case SETTING_HOME_REFRESH:
        return app_settings_home_full_refresh() ? UI_MSG("开启  ›") : UI_MSG("关闭  ›");
    case SETTING_SLEEP:
        return app_settings_staged_shutdown() ? UI_MSG("先浅后深  ›") : UI_MSG("彻底断电  ›");
    case SETTING_FIRMWARE:
        ui_snprintf(label, capacity, "%s  ›", version);
        break;
    default:
        return item->value;
    }
    fit_value(label, 235);
    return label;
}

static void settings_group_label_draw(uint8_t *fb, EpdRect tab, const char *label) {
    int x = tab.x + tab.width / 2, y = tab.y + tab.height / 2;
    int width = tab.width - 30;
    const char *split = strchr(label, '\n');
    if (!split) {
        int px = ui_text_fit_px(UI_TEXT_TITLE, label, width, 42);
        ui_text_fixed_vc(fb, x, y, px, label, EPD_DRAW_ALIGN_CENTER, false);
        return;
    }
    char first[32];
    snprintf(first, sizeof(first), "%.*s", (int)(split - label), label);
    const char *second = split + 1;
    int px = ui_text_fit_px(UI_TEXT_TITLE, first, width, 30);
    int second_px = ui_text_fit_px(UI_TEXT_TITLE, second, width, 30);
    if (second_px < px) px = second_px;
    ui_text_fixed_vc(fb, x, y - 17, px, first, EPD_DRAW_ALIGN_CENTER, false);
    ui_text_fixed_vc(fb, x, y + 17, px, second, EPD_DRAW_ALIGN_CENTER, false);
}

static void settings_main_draw(uint8_t *fb) {
    char version[sizeof(esp_app_get_description()->version) + 2];
    settings_firmware_label(version, sizeof(version));
    EpdRect header = ui_nav_subpage_close_rect();
    int center_y = header.y + header.height / 2;
    int title_px = ui_text_fit_px(UI_TEXT_TITLE, "if-ink OS", 270, 44);
    int version_px = ui_text_fit_px(UI_TEXT_CAPTION, version, 260, 36);
    ui_text_fixed_vc(fb, 36, center_y, title_px, "if-ink OS", EPD_DRAW_ALIGN_LEFT, false);
    ui_text_fixed_vc(fb, UI_LOCK_WIDTH - 36, center_y, version_px, version, EPD_DRAW_ALIGN_RIGHT, false);
    settings_divider(fb, UI_SUBPAGE_RULE_Y, 0, UI_LOCK_WIDTH);

    int tab_y = SETTINGS_GROUP_TOP + SETTINGS_GROUP_HEIGHT / 2;
    int divider_height = ui_i18n_english() ? 52 : 34;
    epd_fill_rect((EpdRect){UI_LOCK_WIDTH / 2 - 1, tab_y - divider_height / 2, 2, divider_height},
                  UI_GRAY_SECTION_LINE, fb);
    for (settings_group_t i = SETTINGS_PERSONAL; i < SETTINGS_GROUP_COUNT; ++i) {
        EpdRect tab = settings_group_rect(i);
        settings_group_label_draw(fb, tab, ui_message(settings_groups[i].label));
        int center_x = tab.x + tab.width / 2;
        if (i == s_main_group)
            epd_fill_rect((EpdRect){center_x - 36, tab.y + tab.height - 8, 72, 5}, UI_GRAY_BLACK, fb);
    }

    int row_height = SETTINGS_LIST_ROW_H;
    int rows = settings_list_rows();
    int pages = settings_list_pages();
    int page = settings_list_page();
    int first = page * rows;
    for (int i = 0; i < rows && first + i < settings_groups[s_main_group].count; ++i) {
        const setting_item_t *item = &settings_groups[s_main_group].items[first + i];
        EpdRect area = settings_list_row_rect(i, row_height);
        int y = area.y + row_height / 2;
        if (i) epd_fill_rect((EpdRect){area.x, area.y, area.width, 2}, UI_GRAY_ITEM_LINE, fb);
        if (item->id == SETTING_ONEDRIVE) {
            int size = ONEDRIVE_SETTINGS_ICON_SIZE;
            ui_bitmap_draw(fb, (EpdRect){67 - size / 2, y - size / 2, size, size}, onedrive_settings_icon);
        } else {
            ui_draw_icon(fb, 67, y, SETTINGS_ICON_PX, item->icon, SETTINGS_ICON_INK);
        }
        char value_buf[96];
        const char *value = ui_message(settings_item_value(item, version, value_buf, sizeof(value_buf)));
        int caption_px = ui_text_fit_px(UI_TEXT_CAPTION, value, 265, row_height - 12);
        int value_width = ui_text_fixed_width_px(caption_px, value);
        ui_text_title_line(fb, (EpdRect){100, area.y, 495 - value_width, row_height},
                           ui_text_effective_px(UI_TEXT_BODY), item->label, UI_GRAY_WHITE);
        ui_text_fixed_vc(fb, 619, y, caption_px, value, EPD_DRAW_ALIGN_RIGHT, false);
    }
    ui_nav_draw_page_arrows(fb, SETTINGS_LIST_PAGER_Y, page, pages, ui_text_effective_px(UI_TEXT_CAPTION));
    ui_nav_draw(fb, 3);
}

// 中文：说明按实际界面字形宽度折行，续行与正文对齐。/ English: wrap instructions to measured UI glyph width with hanging bullet indentation.
static int cloud_guide_bullet(uint8_t *fb, int y, const char *text) {
    text=ui_message(text);
    if(fb)ui_text_fixed(fb, 44, y, ui_text_effective_px(UI_TEXT_CAPTION), "•", EPD_DRAW_ALIGN_LEFT, false);
    while (*text) {
        char line[192] = {0};
        size_t used = 0;
        const char *end = text;
        while (*end) {
            const char *next = end + 1;
            while (((unsigned char)*next & 0xc0) == 0x80) ++next;
            size_t bytes = (size_t)(next - end);
            if (used + bytes >= sizeof(line)) break;
            memcpy(line + used, end, bytes);
            line[used + bytes] = 0;
            if (used && ui_text_fixed_width_px(ui_text_effective_px(UI_TEXT_CAPTION),line) > 578) {
                line[used] = 0;
                break;
            }
            used += bytes;
            end = next;
        }
        if (!used) break;
        if(fb)ui_text_fixed(fb, 66, y, ui_text_effective_px(UI_TEXT_CAPTION), line, EPD_DRAW_ALIGN_LEFT, false);
        y += ui_text_line_height(UI_TEXT_CAPTION);
        text = end;
    }
    return y + 8;
}

// 电量曲线仅连接相邻实际采样；超过半小时的空档留白。
// Connect adjacent measured samples only; leave gaps longer than thirty minutes unfilled.
static int cloud_row_y(int i) { return UI_PAGE_Y(214)+i*(SETTINGS_ROW_H+20); }
static int cloud_guide_heading(void) { return cloud_row_y(3)+20; }
static int cloud_guide_top(void) { return cloud_guide_heading()+ui_text_line_height(UI_TEXT_TITLE)+16; }
static int cloud_scroll_limit(void) {
    int y=cloud_guide_top();
    for(size_t i=0;i<sizeof(cloud_guide)/sizeof(cloud_guide[0]);++i)y=cloud_guide_bullet(NULL,y,cloud_guide[i]);
    y+=24;return y>UI_NAV_TOP?y-UI_NAV_TOP:0;
}

static void draw_battery(uint8_t *fb) {
    back_header(fb, UI_MSG("电池管理"));
    const pmu_snapshot_t *pmu = read_pico_pmu_get();
    int percent = pmu_battery_percent(pmu); bool charging = pmu_battery_charging(pmu);
    char value[64]; ui_snprintf(value, sizeof(value), percent >= 0 ? "%d%%" : "--%%", percent);
    ui_text_fixed_vc(fb, 48,UI_PAGE_Y(246), 82, value, EPD_DRAW_ALIGN_LEFT, false);
    ui_text_vc(fb, 636,UI_PAGE_Y(234), UI_TEXT_BODY, charging ? UI_MSG("充电中") : UI_MSG("未充电"), EPD_DRAW_ALIGN_RIGHT, false);
    unsigned mv = pmu && pmu->present ? (pmu->quick_ok ? pmu->qb_mv : pmu->battery_mv) : 0;
    ui_snprintf(value, sizeof(value), mv ? UI_MSG("电压 %.2f V") : UI_MSG("电压暂不可用"), mv / 1000.0);
    ui_text_fixed_vc(fb, 636,UI_PAGE_Y(284), ui_text_effective_px(UI_TEXT_CAPTION), value, EPD_DRAW_ALIGN_RIGHT, false);
    for (int i = 0; i < 2; ++i) {
        EpdRect box = {36 + i*312,UI_PAGE_Y(346), 300, 68}; bool active = s_battery_week == (i == 1);
        ui_fill_round_rect(fb, box, 18, active ? UI_NAV_ACTIVE_GRAY : UI_GRAY_WHITE);
        ui_draw_round_rect(fb, box, 18, 0x90);
        ui_text_fixed_vc_gray(fb, box.x + 150,UI_PAGE_Y(380), ui_text_effective_px(UI_TEXT_BODY), i ? UI_MSG("近七天") : UI_MSG("近24小时"), EPD_DRAW_ALIGN_CENTER, active?15:0, active?(UI_NAV_ACTIVE_GRAY>>4):15);
    }
    ui_text_vc(fb, 42,UI_PAGE_Y(465), UI_TEXT_HEADING, UI_MSG("电量记录"), EPD_DRAW_ALIGN_LEFT, false);
    const int left=94, right=626, top=UI_PAGE_Y(542), bottom=UI_PAGE_Y(898);
    for (int i=0; i<=4; ++i) {
        int y=bottom-i*(bottom-top)/4; ui_snprintf(value,sizeof(value),"%d",i*25);
        ui_text_fixed_vc(fb,76,y,ui_text_effective_px(UI_TEXT_CAPTION),value,EPD_DRAW_ALIGN_RIGHT,false);
        ui_hairline(fb,y,left,right-left,0xc0);
    }
    time_t clock=time(NULL);
    uint32_t end=clock>=1704067200&&(uint64_t)clock<=UINT32_MAX?(uint32_t)clock:0, window=s_battery_week?BATTERY_HISTORY_WINDOW:86400U;
    uint32_t begin=end>window?end-window:0;
    size_t count=0; const battery_sample_t *samples=battery_history_samples(&count);
    bool demo=false;
#ifdef PICO_HOST_SIMULATOR
    // 只在宿主明确启用时显示标注的模拟曲线，绝不存入TF记录。
    // Show a labeled demonstration only when explicitly enabled on the host; never persist it.
    battery_sample_t example[97];
    if (getenv("PICO_SIM_BATTERY_DEMO")) {
        for(size_t i=0;i<97;++i)example[i]=(battery_sample_t){begin+(uint32_t)(i*window/96),3800,
            (uint8_t)(i<40?94-i/2:i<55?74+(i-40)*26/14:100-(i-55)*15/41),(uint8_t)(i>=40&&i<55)};
        samples=example;count=97;demo=true;
    }
#endif
    int prev_x=0,prev_y=0;uint32_t prev_at=0;size_t shown=0;
    for(size_t i=0;i<count;++i) {
        const battery_sample_t *s=&samples[i];if(s->at<begin||s->at>end)continue;
        int x=left+(int)((uint64_t)(s->at-begin)*(right-left)/window);
        int y=bottom-(int)s->percent*(bottom-top)/100;
        if(prev_at && (demo || s->at-prev_at<=2*BATTERY_HISTORY_INTERVAL)) {
            epd_draw_line(prev_x,prev_y,x,y,UI_GRAY_BLACK,fb);
            epd_draw_line(prev_x,prev_y+1,x,y+1,UI_GRAY_BLACK,fb);
        }
        epd_fill_circle(x,y,2,s->charging?0x70:UI_GRAY_BLACK,fb);
        prev_x=x;prev_y=y;prev_at=s->at;++shown;
    }
    for(int i=0;i<5;++i) {
        time_t stamp=(time_t)(begin+(uint32_t)((uint64_t)i*window/4));struct tm tm;
        if(end && app_zone_localtime(app_settings_time_zone(),stamp,&tm))strftime(value,sizeof(value),s_battery_week?"%m-%d":"%H:%M",&tm);
        else strlcpy(value,"--",sizeof(value));
        ui_text_fixed_vc(fb,left+i*(right-left)/4,UI_PAGE_Y(934),ui_text_effective_px(UI_TEXT_CAPTION),value,
                         i==0?EPD_DRAW_ALIGN_LEFT:i==4?EPD_DRAW_ALIGN_RIGHT:EPD_DRAW_ALIGN_CENTER,false);
    }
    if(!shown)ui_text_fixed_vc(fb,360,UI_PAGE_Y(720),28,end?UI_MSG("尚无记录，开始使用后逐步积累"):UI_MSG("请先设置日期与时间"),EPD_DRAW_ALIGN_CENTER,false);
    else if(shown==1)ui_text_fixed_vc(fb,360,UI_PAGE_Y(720),26,UI_MSG("已开始记录，稍后可查看电量曲线"),EPD_DRAW_ALIGN_CENTER,false);
    ui_text_fixed_vc(fb,36,UI_PAGE_Y(1000),ui_text_effective_px(UI_TEXT_CAPTION),demo?UI_MSG("模拟数据 · 真机使用实际电量记录"):UI_MSG("每15分钟记录一次，休眠和关机期间留白"),EPD_DRAW_ALIGN_LEFT,false);
    ui_text_fixed_vc(fb,36,UI_PAGE_Y(1046),ui_text_effective_px(UI_TEXT_CAPTION),UI_MSG("暂无分项耗电数据"),EPD_DRAW_ALIGN_LEFT,false);
    ui_nav_draw(fb,3);
}

// 信息页保持一屏，在线升级使用独立来源，本地升级保留TF卡流程。
// Keep information within one screen; online updates use our feed, local updates retain the TF workflow.
static EpdRect firmware_update_rect(int index) { return (EpdRect){30+324*index,UI_NAV_TOP-218,300,80}; }
static EpdRect firmware_support_rect(void) { return (EpdRect){30,UI_NAV_TOP-112,624,80}; }

static void firmware_info_lines_draw(uint8_t *fb, const char *const *lines, size_t count, int first_y, int step) {
    int body_px = ui_text_effective_px(UI_TEXT_BODY);
    for (size_t i = 0; i < count; ++i) {
        int px = ui_text_fit_px(UI_TEXT_BODY, lines[i], UI_LOCK_WIDTH - 72, 64);
        if (px < body_px) body_px = px;
    }
    for (size_t i = 0; i < count; ++i)
        ui_text_fixed_vc(fb, UI_LOCK_WIDTH / 2, first_y + step * (int)i, body_px, lines[i], EPD_DRAW_ALIGN_CENTER, false);
}

static void firmware_info_draw(uint8_t *fb) {
    back_header(fb,UI_MSG("固件信息"));
    const EpdRect logo = {168,194,FIRMWARE_LOGO_SIZE,FIRMWARE_LOGO_SIZE};
    ui_bitmap_draw(fb, logo, firmware_logo);
    const int label_x = logo.x + logo.width + 46;
    const char *version = esp_app_get_description()->version;
    ui_text_vc(fb, label_x, logo.y + 51, UI_TEXT_TITLE, "if-ink OS", EPD_DRAW_ALIGN_LEFT, false);
    int version_px = ui_text_fit_px(UI_TEXT_CAPTION, version, UI_LOCK_WIDTH - label_x - 30, 44);
    ui_text_fixed_vc(fb, label_x, logo.y + 118, version_px, version, EPD_DRAW_ALIGN_LEFT, false);
    static const char *const features[] = {
        UI_MSG("极简风格的阅读固件"),
        UI_MSG("内置多家云端服务拉取内容"),
        UI_MSG("支持 Markdown 文档格式"),
        UI_MSG("搭配 Obsidian 插件一键推送笔记长文"),
    };
    firmware_info_lines_draw(fb, features, sizeof(features) / sizeof(features[0]), 466, 77);
    const char *notice = pico_ota_boot_unconfirmed() ? UI_MSG("固件启动未确认") : s_notice;
    if (notice[0]) ui_text_vc(fb,342,UI_NAV_TOP-256,UI_TEXT_CAPTION,notice,EPD_DRAW_ALIGN_CENTER,false);
    ui_draw_button(fb,firmware_update_rect(0),UI_MSG("在线升级"),false);
    ui_draw_button(fb,firmware_update_rect(1),UI_MSG("本地升级"),false);
    ui_draw_button(fb,firmware_support_rect(),UI_MSG("反馈与支持"),false);
    ui_nav_draw(fb,3);
}

static void firmware_support_bitmap_draw(uint8_t *fb, const uint8_t *run, int width, int height, int top) {
    const int left = (UI_LOCK_WIDTH - width) / 2;
    for (int row = 0; row < height; ++row) {
        for (int x = 0; x < width; run += 2) {
            int length = run[0];
            uint8_t gray = run[1];
            if (gray != (UI_GRAY_WHITE & 0xf0))
                epd_fill_rect((EpdRect){left + x, top + row, length, 1}, gray, fb);
            x += length;
        }
    }
}

static void firmware_support_draw(uint8_t *fb) {
    back_header(fb, UI_MSG("反馈与支持"));
    firmware_support_bitmap_draw(fb, support_qr_runs, SUPPORT_QR_SIZE, SUPPORT_QR_SIZE, 156);
    const char *intro = UI_MSG("关注作者，提交建议和想法");
    int intro_px = ui_text_fit_px(UI_TEXT_BODY, intro, UI_LOCK_WIDTH - 72, 48);
    ui_text_fixed_vc(fb, UI_LOCK_WIDTH / 2, 412, intro_px, intro, EPD_DRAW_ALIGN_CENTER, false);
    firmware_support_bitmap_draw(fb, support_case_runs, SUPPORT_CASE_WIDTH, SUPPORT_CASE_HEIGHT, 454);
    static const char *const support[] = {
        UI_MSG("欢迎了解极简风磁吸保护壳"),
        UI_MSG("为作者买杯咖啡，支持后续开发"),
    };
    firmware_info_lines_draw(fb, support, sizeof(support) / sizeof(support[0]), UI_NAV_TOP - 112, 54);
    ui_nav_draw(fb,3);
}

// 进度最多五秒更新一次，仅重绘条和数字；阶段变化及时显示。
// Progress changes at most once per five seconds within the bar/count area; stage changes remain immediate.
static void online_close(void){
    if_update_close();
    if_update_status_t status;if_update_get_status(&status);
    // 已切换启动槽后必须重启，不把安装完成误报为取消。/ Once activated, restart rather than reporting a completed installation as cancelled.
    if(status.state==IF_UPDATE_READY)esp_restart();
}
static EpdRect online_action_rect(void){return (EpdRect){36,UI_NAV_TOP-104,612,88};}
static EpdRect online_stats_rect(void){
    EpdRect action=online_action_rect();
    return (EpdRect){action.x,action.y-96,action.width,88};
}
static int online_versions_top(void){return UI_PAGE_Y(210)+SETTINGS_ROW_H;}
static EpdRect online_channel_rect(if_update_channel_t channel){
    const int heading_height=SETTINGS_ROW_H;
    const int height=heading_height+24;
    return (EpdRect){60,online_versions_top()+heading_height+height*channel,588,height};
}
static const char *online_channel_name(if_update_channel_t channel){
    return channel==IF_UPDATE_STABLE?UI_MSG("稳定版"):UI_MSG("测试版");
}
static bool online_offer_selectable(const if_update_status_t *status,if_update_channel_t channel){
    return !s_online_pending&&!(status->busy&&status->installing)&&status->state!=IF_UPDATE_READY&&
           status->offers[channel].state==IF_UPDATE_AVAILABLE;
}
static void online_channel_draw(uint8_t *fb,const if_update_status_t *status,if_update_channel_t channel){
    const EpdRect area=online_channel_rect(channel);
    const if_update_offer_t *offer=&status->offers[channel];
    const int center_y=area.y+area.height/2;
    const int value_x=627;
    const bool checking=s_online_pending||offer->state==IF_UPDATE_CHECKING;
    const bool selected=s_online_confirm?channel==s_online_channel:
                        status->installing&&channel==status->channel;
    const char *value=checking?UI_MSG("正在检查更新…"):
                      offer->version[0]?offer->version:offer->message;
    const int px=ui_text_fit_px(UI_TEXT_CAPTION,value,382,area.height);
    ui_text_vc(fb,area.x+36,center_y,UI_TEXT_BODY,online_channel_name(channel),EPD_DRAW_ALIGN_LEFT,false);
    ui_text_fixed_vc(fb,value_x,center_y,px,value,EPD_DRAW_ALIGN_RIGHT,false);
    if(selected&&offer->version[0])epd_fill_circle(area.x+12,center_y,8,UI_GRAY_BLACK,fb);
    epd_fill_rect((EpdRect){area.x+12,area.y+area.height,area.width-12,2},UI_GRAY_ITEM_LINE,fb);
}
static void online_text(uint8_t *fb,int y,const char *text){
    int px=ui_text_fit_px(UI_TEXT_CAPTION,text,612,60);
    ui_text_fixed_vc(fb,342,y,px,text,EPD_DRAW_ALIGN_CENTER,false);
}
static void online_stats_draw(uint8_t *fb){
    const EpdRect area=online_stats_rect();
    const char *label=UI_MSG("同意上报本机序列号和当前版本用于统计装机数量");
    const int x=area.x+10, text_x=x+46;
    const int px=ui_text_effective_px(UI_TEXT_CAPTION);
    const bool wrap=ui_text_fixed_width_px(px,label)>area.x+area.width-text_x;
    const int y=area.y+area.height-(wrap?area.height/2:24);
    const EpdRect box={x,y-17,34,34};
    if(ota_stats_enabled()){
        epd_fill_rect(box,UI_GRAY_BLACK,fb);
        for(int d=0;d<3;++d){
            epd_draw_line(x+7,y+d,x+14,y+7+d,UI_GRAY_WHITE,fb);
            epd_draw_line(x+14,y+7+d,x+26,y-8+d,UI_GRAY_WHITE,fb);
        }
    }else{
        epd_draw_rect(box,UI_GRAY_BLACK,fb);
        epd_draw_rect((EpdRect){box.x+1,box.y+1,box.width-2,box.height-2},UI_GRAY_BLACK,fb);
    }
    if(wrap){
        const int line_offset=(px+5)/2;
        ui_text_fixed_vc(fb,text_x,y-line_offset,px,UI_MSG("同意上报本机序列号和当前版本"),EPD_DRAW_ALIGN_LEFT,false);
        ui_text_fixed_vc(fb,text_x,y+line_offset,px,UI_MSG("用于统计装机数量"),EPD_DRAW_ALIGN_LEFT,false);
    }else ui_text_fixed_vc(fb,text_x,y,px,label,EPD_DRAW_ALIGN_LEFT,false);
    if(s_online_stats_save_failed)online_text(fb,area.y-20,UI_MSG("保存失败，请重试"));
}
static EpdRect online_progress_rect(void){return (EpdRect){36,UI_PAGE_Y(620),612,164};}
static void online_progress_draw(uint8_t *fb,const if_update_status_t *status){
    epd_fill_rect(online_progress_rect(),0xff,fb);
    int filled=status->total?(int)((uint64_t)status->received*588/status->total):0;
    if(filled>588)filled=588;
    epd_fill_rect((EpdRect){48,UI_PAGE_Y(648),588,6},0xd0,fb);
    if(filled)epd_fill_rect((EpdRect){48,UI_PAGE_Y(648),filled,6},0x44,fb);
    char text[64]="";
    if(status->total)ui_snprintf(text,sizeof(text),"%u%% · %u / %u KB",
        (unsigned)((uint64_t)status->received*100/status->total),(unsigned)(status->received/1024),(unsigned)((status->total+1023)/1024));
    online_text(fb,716,text);
}
static void online_remember(const if_update_status_t *status){
    s_online_drawn=*status;s_online_drawn_valid=true;s_online_seen=status->revision;
}
static bool online_stage_changed(const if_update_status_t *status){
    if(!s_online_drawn_valid||status->state!=s_online_drawn.state||status->busy!=s_online_drawn.busy||
       status->installing!=s_online_drawn.installing||
       status->channel!=s_online_drawn.channel||status->downgrade!=s_online_drawn.downgrade||
       status->total!=s_online_drawn.total||strcmp(status->message,s_online_drawn.message)||
       strcmp(status->current,s_online_drawn.current)||strcmp(status->version,s_online_drawn.version))return true;
    for(int i=0;i<IF_UPDATE_CHANNEL_COUNT;++i){
        const if_update_offer_t *offer=&status->offers[i], *before=&s_online_drawn.offers[i];
        if(offer->state!=before->state||offer->downgrade!=before->downgrade||
           strcmp(offer->version,before->version)||strcmp(offer->message,before->message))return true;
    }
    return false;
}
static EpdRect online_update_rect(bool progress_only){
    if(progress_only)return online_progress_rect();
    return (EpdRect){36,UI_PAGE_Y(190),612,UI_NAV_TOP-UI_PAGE_Y(190)};
}
static app_redraw_t online_status_redraw(int64_t now_ms,const if_update_status_t *status){
    bool stage_changed=online_stage_changed(status);
    unsigned percent=status->total?(unsigned)((uint64_t)status->received*100/status->total):0;
    unsigned drawn=s_online_drawn.total?(unsigned)((uint64_t)s_online_drawn.received*100/s_online_drawn.total):0;
    if(stage_changed||(status->revision!=s_online_seen&&percent!=drawn&&now_ms-s_online_drawn_at>=5000)){
        s_online_progress_only=!stage_changed;
        s_online_drawn_at=now_ms;return APP_REDRAW_AREA;
    }
    return APP_REDRAW_NONE;
}
static EpdRect online_confirm_rect(bool confirm) {
    EpdRect action=online_action_rect();
    action.width=(action.width-24)/2;
    if(confirm)action.x+=action.width+24;
    return action;
}
static void online_draw(uint8_t *fb){
    if_update_status_t status;if_update_get_status(&status);
    back_header(fb,UI_MSG("在线升级"));
    row(fb,UI_PAGE_Y(210),UI_MSG("当前版本"),status.current);
    const int versions_top=online_versions_top();
    epd_fill_rect((EpdRect){36,versions_top,612,2},UI_GRAY_BLACK,fb);
    ui_text_vc(fb,54,versions_top+SETTINGS_ROW_H/2,UI_TEXT_BODY,
               UI_MSG("在线版本"),EPD_DRAW_ALIGN_LEFT,false);
    online_channel_draw(fb,&status,IF_UPDATE_STABLE);
    online_channel_draw(fb,&status,IF_UPDATE_BETA);
    if(s_online_confirm){
        const if_update_offer_t *offer=&status.offers[s_online_channel];
        online_text(fb,UI_PAGE_Y(626),offer->downgrade?UI_MSG("确认安装较早版本？"):UI_MSG("确认安装这个版本？"));
        online_text(fb,UI_PAGE_Y(690),offer->version);
        online_text(fb,846,UI_MSG("安装期间请保持供电"));
        ui_draw_button(fb,online_confirm_rect(false),UI_MSG("取消"),false);
        EpdRect install=online_confirm_rect(true);
        if(status.busy){
            const char *label=UI_MSG("确认安装");
            int px=ui_text_fit_px(UI_TEXT_BODY,label,install.width-24,install.height-16);
            ui_fill_round_rect(fb,install,UI_BTN_RADIUS,0xe0);
            ui_text_fixed_vc_gray(fb,install.x+install.width/2,install.y+install.height/2,
                                  px,label,EPD_DRAW_ALIGN_CENTER,8,14);
        }else ui_draw_button(fb,install,UI_MSG("确认安装"),false);
    }else{
        if(!s_online_pending&&status.installing)online_text(fb,UI_PAGE_Y(580),status.message);
        if(!s_online_pending&&status.installing&&status.busy){
            online_progress_draw(fb,&status);
            online_text(fb,846,UI_MSG("安装期间请保持供电"));
        }
        online_stats_draw(fb);
        if(!s_online_pending&&status.state!=IF_UPDATE_VERIFYING)
            ui_draw_button(fb,online_action_rect(),status.state==IF_UPDATE_READY?UI_MSG("立即重启"):
                status.busy?UI_MSG("取消"):UI_MSG("检查更新"),false);
    }
    online_remember(&status);
    ui_nav_draw(fb,3);
}

#include "banner_editor_ui.h"

static void quote_font_size_draw(uint8_t *fb){
    ui_text_vc(fb,36,220,UI_TEXT_BODY,UI_MSG("修改字号"),EPD_DRAW_ALIGN_LEFT,false);
    char size[32];ui_snprintf(size,sizeof(size),"%d px",s_quote_px);
    ui_text_vc(fb,648,220,UI_TEXT_BODY,size,EPD_DRAW_ALIGN_RIGHT,false);
    banner_slider_draw(fb,300,s_quote_px,CONTENT_QUOTE_SIZE_MIN,CONTENT_QUOTE_SIZE_MAX,true);
}

static int settings_config_section_top(config_action_t action) {
    return UI_SUBPAGE_RULE_Y + 25 + action * 304;
}

static EpdRect settings_config_button(config_action_t action) {
    return (EpdRect){36, settings_config_section_top(action) + 74, 612, 74};
}

static ui_action_card_t settings_reset_card(void) {
    return ui_nav_action_card(2 * ui_text_line_height(UI_TEXT_CAPTION) + 20);
}

static void settings_draw_reset_card(uint8_t *fb) {
    ui_action_card_t card = settings_reset_card();
    ui_nav_draw_action_card(fb, card);
    ui_nav_close_in(fb, card.close);
    int body = ui_text_line_height(UI_TEXT_BODY);
    int caption = ui_text_line_height(UI_TEXT_CAPTION);
    const char *title = UI_MSG("重置设备设置");
    int title_px = ui_text_fit_px(UI_TEXT_BODY, title, card.close.x - 52, body);
    ui_text_fixed_vc(fb, 36, card.top + 20 + body / 2, title_px,
                     title, EPD_DRAW_ALIGN_LEFT, false);
    const char *const details[] = {
        UI_MSG("清除设备内的设置、WiFi 和坚果云配置。"),
        UI_MSG("只保存在设备内的旧阅读记录也会清除。"),
        UI_MSG("TF 卡上的文件、阅读记录和备份会保留。"),
        UI_MSG("确认后设备将重启。"),
    };
    int y = card.top + 30 + body + caption / 2;
    for (size_t i = 0; i < sizeof(details) / sizeof(details[0]); ++i) {
        int px = ui_text_fit_px(UI_TEXT_CAPTION, details[i], 612, caption);
        ui_text_fixed_vc(fb, 36, y, px, details[i], EPD_DRAW_ALIGN_LEFT, false);
        y += caption + 8;
    }
    const char *const actions[] = {UI_MSG("确认重置"), UI_MSG("取消")};
    ui_nav_draw_action_row(fb, actions, 2);
}

static void settings_draw_config(uint8_t *fb) {
    const char *const titles[] = {UI_MSG("保存"), UI_MSG("恢复"), UI_MSG("重置")};
    const char *const buttons[] = {
        UI_MSG("保存当前配置到 TF 卡"),
        s_config_confirm ? UI_MSG("再次点按，确认恢复配置") : UI_MSG("从 TF 卡恢复配置"),
        UI_MSG("重置设备设置"),
    };
    const char *const help[][2] = {
        {UI_MSG("备份设备设置、WiFi 和坚果云配置。"),
         UI_MSG("备份含WiFi和坚果云应用密码，请妥善保管。")},
        {UI_MSG("读取 TF 卡根目录的 Pico-settings.backup。"),
         UI_MSG("保留卡上的续读进度和每日阅读统计。")},
        {UI_MSG("清除设备内部设置并重启。"),
         UI_MSG("TF 卡上的文件、阅读记录和备份会保留。")},
    };
    back_header(fb, UI_MSG("保存与恢复"));
    for (config_action_t action = CONFIG_SAVE; action < CONFIG_ACTION_COUNT; ++action) {
        int top = settings_config_section_top(action);
        if (action != CONFIG_SAVE) settings_divider(fb, top - 19, 36, 612);
        section(fb, top, titles[action]);
        ui_draw_button(fb, settings_config_button(action), buttons[action], false);
        for (int i = 0; i < 2; ++i) {
            int px = ui_text_fit_px(UI_TEXT_CAPTION, help[action][i], 612, 34);
            ui_text_fixed_vc(fb, 36, top + 174 + i * 39, px, help[action][i],
                             EPD_DRAW_ALIGN_LEFT, false);
        }
        if (s_config_feedback == action && s_notice[0]) {
            int px = ui_text_fit_px(UI_TEXT_CAPTION, s_notice, 612, 36);
            ui_text_fixed_vc(fb, 36, top + 256, px, s_notice, EPD_DRAW_ALIGN_LEFT, false);
        }
    }
    if (s_reset_confirm) settings_draw_reset_card(fb);
    ui_nav_draw(fb, 3);
}

static bool cloud_settings_page(void) {
    return s_page == SETTINGS_ONEDRIVE || s_page == SETTINGS_ONEDRIVE_FOLDERS || s_page == SETTINGS_NUTSTORE_FOLDERS;
}

static void onedrive_settings_open(void) {
    cloud_use_service(CLOUD_ONEDRIVE);
    s_cloud_settings_seen = 0;
    s_cloud_settings_drawn_at = 0;
    s_page = SETTINGS_ONEDRIVE;
}

static EpdRect onedrive_button(int index) {
    return (EpdRect){36, UI_PAGE_Y(310) + index * 106, 612, 74};
}

static EpdRect cloud_folder_select_button(void) {
    return (EpdRect){36, UI_PAGE_Y(980), 612, 74};
}

static int cloud_folder_list_top(void) {
    return UI_PAGE_Y(282);
}

static int cloud_folder_rows(void) {
    return ui_list_visible_rows(cloud_folder_list_top(), UI_PAGE_Y(902), ui_list_row_height(false));
}

static int cloud_folder_pages(unsigned count) {
    int rows = cloud_folder_rows();
    return count ? (count + rows - 1) / rows : 1;
}

static void cloud_settings_center(uint8_t *fb, int y, int px, const char *value) {
    ui_text_fixed_vc(fb, 342, UI_PAGE_Y(y), ui_text_fit_px(px, value, 612, 42), value, EPD_DRAW_ALIGN_CENTER, false);
}

static void cloud_settings_draw(uint8_t *fb) {
    if (s_page == SETTINGS_NUTSTORE_FOLDERS) {
        back_header(fb, UI_MSG("默认文件夹"));
        cloud_folder_picker_draw(&s_settings_nutstore_picker, fb);
        ui_nav_draw(fb, 3);
        return;
    }
    cloud_status_t status;
    cloud_get_status(&status);
    if (s_page == SETTINGS_ONEDRIVE) {
        back_header(fb, "OneDrive");
        char folder[ONEDRIVE_PATH_MAX];
        onedrive_folder(folder);
        bool linked = onedrive_linked();
        if (!onedrive_available()) {
            cloud_settings_center(fb, 248, UI_TEXT_BODY, UI_MSG("当前固件未配置 OneDrive"));
        } else if (status.busy) {
            if (status.auth_code[0]) {
                cloud_settings_center(fb, 274, UI_TEXT_BODY, UI_MSG("请在手机或电脑打开以下地址"));
                cloud_settings_center(fb, 340, UI_TEXT_BODY, status.auth_site);
                cloud_settings_center(fb, 420, UI_TEXT_TITLE, status.auth_code);
            } else cloud_settings_center(fb, 274, UI_TEXT_BODY, status.message);
            ui_draw_button(fb, cloud_folder_select_button(), UI_MSG("取消"), false);
        } else {
            cloud_settings_center(fb, 216, UI_TEXT_BODY, linked ? UI_MSG("已获微软授权") : UI_MSG("需要微软授权"));
            ui_draw_button(fb, onedrive_button(0), linked ? UI_MSG("重新授权") : UI_MSG("微软授权"), true);
            if (linked) {
                ui_draw_button(fb, onedrive_button(1), UI_MSG("选择拉取目录"), false);
                cloud_settings_center(fb, 529, UI_TEXT_CAPTION, folder[0] ? folder : UI_MSG("OneDrive 根目录"));
                char limit[96];
                ui_snprintf(limit, sizeof(limit), ui_message(UI_MSG("设备最多列出 %u 个可同步文件")), ONEDRIVE_ENTRY_MAX);
                cloud_settings_center(fb, 572, UI_TEXT_CAPTION, limit);
                ui_draw_button(fb, onedrive_button(3), UI_MSG("解除授权"), false);
            }
            cloud_settings_center(fb, 754, UI_TEXT_BODY, status.message);
        }
    } else {
        back_header(fb, UI_MSG("选择拉取目录"));
        cloud_settings_center(fb, 204, UI_TEXT_CAPTION, s_cloud_browse_path[0] ? s_cloud_browse_path : UI_MSG("OneDrive 根目录"));
        if (s_cloud_browse_path[0] && !status.busy) {
            ui_draw_icon(fb, 70, UI_PAGE_Y(250), 30, UI_ICON_CHEVRON_LEFT, UI_GRAY_BLACK);
            ui_text_vc(fb, 98, UI_PAGE_Y(250), UI_TEXT_CAPTION, UI_MSG("上一级"), EPD_DRAW_ALIGN_LEFT, false);
        }
        if (status.busy || !status.folders_ready || !s_cloud_browse_started) {
            cloud_settings_center(fb, 426, UI_TEXT_BODY, status.message[0] ? status.message : UI_MSG("读取失败，请重试"));
            ui_draw_button(fb, cloud_folder_select_button(), status.busy ? UI_MSG("取消") : UI_MSG("重试"), false);
        } else {
            int rows = cloud_folder_rows(), step = ui_list_row_height(false);
            for (int i = 0; i < rows; ++i) {
                cloud_entry_t entry;
                if (!cloud_get_entry(s_cloud_folder_page * rows + i, &entry)) break;
                int top = cloud_folder_list_top() + i * step;
                ui_draw_icon(fb, 60, top + step / 2, 30, UI_ICON_FOLDER, UI_GRAY_BLACK);
                fit_value(entry.name, 484);
                ui_text_vc(fb, 93, top + step / 2, UI_TEXT_BODY, entry.name, EPD_DRAW_ALIGN_LEFT, false);
                ui_draw_icon(fb, 612, top + step / 2, 26, UI_ICON_CHEVRON_RIGHT, 0x60);
                ui_hairline(fb, top + step - 1, 36, 648, 0xc0);
            }
            if (!status.count)
                cloud_settings_center(fb, 426, UI_TEXT_BODY, UI_MSG("没有子文件夹"));
            if (status.listing_partial)
                cloud_settings_center(fb, 1080, UI_TEXT_CAPTION, UI_MSG("云端目录未全部返回"));
            ui_nav_draw_page_arrows(fb, UI_PAGE_Y(936), s_cloud_folder_page,
                                    cloud_folder_pages(status.count), ui_text_effective_px(UI_TEXT_CAPTION));
            ui_draw_button(fb, cloud_folder_select_button(), UI_MSG("使用此文件夹"), true);
        }
    }
    ui_nav_draw(fb, 3);
}

static app_redraw_t cloud_settings_back(void) {
    cloud_leave();
    if (s_page == SETTINGS_NUTSTORE_FOLDERS) s_page = SETTINGS_CLOUD;
    else if (s_page == SETTINGS_ONEDRIVE_FOLDERS) onedrive_settings_open();
    else s_page = SETTINGS_MAIN;
    return APP_REDRAW_PAGE;
}

static app_redraw_t cloud_settings_turn(int direction) {
    if (s_page == SETTINGS_NUTSTORE_FOLDERS)
        return cloud_folder_picker_turn(&s_settings_nutstore_picker, direction);
    if (s_page != SETTINGS_ONEDRIVE_FOLDERS) return APP_REDRAW_NONE;
    cloud_status_t status;
    cloud_get_status(&status);
    int page = s_cloud_folder_page + direction;
    if (status.busy || !status.folders_ready || !s_cloud_browse_started || page < 0 || page >= cloud_folder_pages(status.count))
        return APP_REDRAW_NONE;
    s_cloud_folder_page = page;
    return APP_REDRAW_PAGE;
}

static app_redraw_t cloud_settings_browse(void) {
    s_cloud_folder_page = 0;
    s_page = SETTINGS_ONEDRIVE_FOLDERS;
    s_cloud_browse_started = cloud_onedrive_browse(s_cloud_browse_path) == ESP_OK;
    return APP_REDRAW_PAGE;
}

static app_redraw_t nutstore_folder_picker_open(void) {
    cloud_use_service(CLOUD_NUTSTORE);
    s_cloud_settings_seen = 0;
    s_cloud_settings_drawn_at = 0;
    s_page = SETTINGS_NUTSTORE_FOLDERS;
    cloud_folder_picker_open(&s_settings_nutstore_picker, CLOUD_NUTSTORE);
    return APP_REDRAW_PAGE;
}

static app_redraw_t cloud_settings_gesture(app_ctx_t *ctx, const ui_gesture_event_t *ev) {
    if (s_page == SETTINGS_NUTSTORE_FOLDERS) {
        if (ev->type == UI_GESTURE_SWIPE_U || ev->type == UI_GESTURE_SWIPE_L)
            return cloud_settings_turn(1);
        if (ev->type == UI_GESTURE_SWIPE_D || ev->type == UI_GESTURE_SWIPE_R)
            return cloud_settings_turn(-1);
    }
    if (ev->type != UI_GESTURE_TAP) return APP_REDRAW_NONE;
    if (settings_close_hit(ev)) return cloud_settings_back();
    int tab = ui_nav_hit(ev->x0, ev->y0);
    if (tab >= 0 && tab != 3 && tab == ui_nav_hit(ev->x, ev->y)) {
        ui_nav_request(ctx, tab);
        return APP_REDRAW_NONE;
    }
    if (s_page == SETTINGS_NUTSTORE_FOLDERS) {
        cloud_folder_picker_result_t result = cloud_folder_picker_tap(&s_settings_nutstore_picker, ctx, ev->x0, ev->y0);
        if (result == CLOUD_FOLDER_PICKER_CLOSE) return cloud_settings_back();
        return result == CLOUD_FOLDER_PICKER_REDRAW ? APP_REDRAW_PAGE : APP_REDRAW_NONE;
    }
    cloud_status_t status;
    cloud_get_status(&status);
    bool footer = ui_rect_hit(cloud_folder_select_button(), ev->x0, ev->y0);
    if (status.busy) {
        if (!footer) return APP_REDRAW_NONE;
        cloud_cancel();
        return APP_REDRAW_PAGE;
    }
    if (s_page == SETTINGS_ONEDRIVE) {
        if (!onedrive_available()) return APP_REDRAW_NONE;
        if (ui_rect_hit(onedrive_button(0), ev->x0, ev->y0)) {
            cloud_onedrive_authorize();
            return APP_REDRAW_PAGE;
        }
        if (!onedrive_linked()) return APP_REDRAW_NONE;
        if (ui_rect_hit(onedrive_button(1), ev->x0, ev->y0)) {
            onedrive_folder(s_cloud_browse_path);
            return cloud_settings_browse();
        }
        if (ui_rect_hit(onedrive_button(3), ev->x0, ev->y0)) {
            esp_err_t result = onedrive_unlink();
            onedrive_settings_open();
            ui_nav_notice_show(result == ESP_OK ? UI_MSG("已解除授权") : UI_MSG("解除授权失败"), ctx->now_ms);
            return APP_REDRAW_PAGE;
        }
        return APP_REDRAW_NONE;
    }
    if (s_cloud_browse_path[0] && ev->y0 >= UI_PAGE_Y(224) && ev->y0 < UI_PAGE_Y(282) && ev->x0 < 265) {
        char *parent = strrchr(s_cloud_browse_path, '/');
        if (parent) *parent = '\0';
        else s_cloud_browse_path[0] = '\0';
        return cloud_settings_browse();
    }
    if (footer) {
        if (!status.folders_ready || !s_cloud_browse_started) return cloud_settings_browse();
        esp_err_t saved = onedrive_save_folder(s_cloud_browse_path);
        if (saved != ESP_OK) {
            ui_nav_notice_show(UI_MSG("设置保存失败，请重试"), ctx->now_ms);
            return APP_REDRAW_PAGE;
        }
        return cloud_settings_back();
    }
    if (!status.folders_ready || !s_cloud_browse_started) return APP_REDRAW_NONE;
    for (int direction = -1; direction <= 1; direction += 2)
        if (ui_rect_hit(ui_nav_page_arrow_rect(direction, UI_PAGE_Y(936)), ev->x0, ev->y0))
            return cloud_settings_turn(direction);
    int y = ev->y0 - cloud_folder_list_top();
    if (y >= 0 && y < cloud_folder_rows() * ui_list_row_height(false)) {
        cloud_entry_t entry;
        int index = s_cloud_folder_page * cloud_folder_rows() + y / ui_list_row_height(false);
        if (cloud_get_entry(index, &entry)) {
            char path[ONEDRIVE_PATH_MAX];
            int n = ui_snprintf(path, sizeof(path), "%s%s%s", s_cloud_browse_path,
                                s_cloud_browse_path[0] ? "/" : "", entry.href);
            if (n > 0 && n < (int)sizeof(path) && cloud_relative_path(path)) {
                strcpy(s_cloud_browse_path, path);
                return cloud_settings_browse();
            }
            ui_nav_notice_show(UI_MSG("文件夹路径过长"), ctx->now_ms);
            return APP_REDRAW_PAGE;
        }
    }
    return APP_REDRAW_NONE;
}

static void render(app_ctx_t *ctx, uint8_t *fb) {
    SHELF_PERF_SCOPE(nav_render_perf,SP_NAV_RENDER,3,s_page);
    if(wallpaper_picker_page()){app_files_wallpaper_render(ctx,fb);return;}
    (void)ctx;
    ui_clear_page(fb);
    ui_nav_status(fb);
    if (s_page == SETTINGS_MAIN) { settings_main_draw(fb); return; }
#ifdef IFINK_BLE_PAGER
    if (s_page == SETTINGS_BLE_PAGER) { ble_pager_draw(fb); return; }
#endif
    if (s_page == SETTINGS_DICTIONARY) { ui_dictionary_catalog_draw(fb); return; }
    if (s_page == SETTINGS_INPUT) { ui_standard_font_draw(fb); return; }
    if (cloud_settings_page()) { cloud_settings_draw(fb); return; }
    if(s_page==SETTINGS_BATTERY){draw_battery(fb);return;}
    if(s_page==SETTINGS_FIRMWARE_INFO){firmware_info_draw(fb);return;}
    if(s_page==SETTINGS_FIRMWARE_SUPPORT){firmware_support_draw(fb);return;}
    if(s_page==SETTINGS_ONLINE_UPDATE){online_draw(fb);return;}
    if(s_page==SETTINGS_CLOUD){
        cloud_config_t cfg;cloud_config_load(&cfg);
        char folder[241],account[129];ui_snprintf(folder,sizeof(folder),"%s",cfg.folder);ui_snprintf(account,sizeof(account),"%s",cfg.account[0]?cfg.account:UI_MSG("未设置"));fit_value(folder,330);fit_value(account,330);
        row(fb, cloud_row_y(0)-s_cloud_scroll, UI_MSG("账号"), account);
        row(fb, cloud_row_y(1)-s_cloud_scroll, UI_MSG("应用密码"),
            cloud_config_valid(&cfg,true) ? UI_MSG("已保存  ›") : UI_MSG("未设置  ›"));
        row(fb, cloud_row_y(2)-s_cloud_scroll, UI_MSG("默认文件夹"), folder);
        memset(cfg.password, 0, sizeof(cfg.password));
        ui_text(fb,44,cloud_guide_heading()-s_cloud_scroll,UI_TEXT_TITLE,UI_MSG("使用说明"),EPD_DRAW_ALIGN_LEFT,false);

        int guide_y=cloud_guide_top()-s_cloud_scroll;
        for(size_t i=0;i<sizeof(cloud_guide)/sizeof(cloud_guide[0]);++i)
            guide_y = cloud_guide_bullet(fb,guide_y,cloud_guide[i]);
        if(s_notice[0])ui_text(fb,44,guide_y+12,UI_TEXT_CAPTION,s_notice,EPD_DRAW_ALIGN_LEFT,false);
        epd_fill_rect((EpdRect){0,0,UI_LOCK_WIDTH,UI_PAGE_Y(190)},UI_GRAY_WHITE,fb);
        ui_nav_status(fb);back_header(fb,UI_MSG("坚果云同步"));
        ui_nav_draw(fb,3);return;
    }
    if (s_page == SETTINGS_UPGRADE) {
        back_header(fb, UI_MSG("本地升级"));
        settings_region(fb,(EpdRect){36,UI_PAGE_Y(202), 612, 120});
        ui_text(fb, 60,UI_PAGE_Y(224), 22, UI_MSG("当前版本"), EPD_DRAW_ALIGN_LEFT, false);
        ui_text(fb, 60,UI_PAGE_Y(264), 29, esp_app_get_description()->version, EPD_DRAW_ALIGN_LEFT, false);
        settings_region(fb,(EpdRect){36,UI_PAGE_Y(356), 612, 344});
        ui_text(fb, 60,UI_PAGE_Y(383), 29, s_upgrade_confirm ? UI_MSG("确认 IF Edition 升级") : UI_MSG("TF 卡升级"), EPD_DRAW_ALIGN_LEFT, false);
        ui_text(fb, 60,UI_PAGE_Y(447), 23, UI_MSG("根目录：Pico-IF-update.bin"), EPD_DRAW_ALIGN_LEFT, false);
        ui_text(fb, 60,UI_PAGE_Y(510), 23, s_local_update.ready ? s_local_update.candidate_version : UI_MSG("请放入 IF Edition 升级包"), EPD_DRAW_ALIGN_LEFT, false);
        if (s_upgrade_confirm) {
            ui_text(fb, 60,UI_PAGE_Y(559), 21, UI_MSG("升级期间请保持供电"), EPD_DRAW_ALIGN_LEFT, false);
            ui_draw_button(fb, (EpdRect){60,UI_PAGE_Y(613), 260, 64}, UI_MSG("取消"), false);
            ui_draw_button(fb, (EpdRect){364,UI_PAGE_Y(613), 260, 64}, UI_MSG("确认升级"), true);
        } else {
            ui_draw_button(fb, (EpdRect){60,UI_PAGE_Y(613), 564, 64}, s_local_pending ? UI_MSG("正在安装，请勿断电") : s_local_update.ready ? UI_MSG("安装 TF 卡升级包") : UI_MSG("重新检查 TF 卡"), s_local_update.ready);
        }
        if (s_upgrade_notice[0]) ui_text(fb, 48,UI_PAGE_Y(760), 21, s_upgrade_notice, EPD_DRAW_ALIGN_LEFT, false);
        ui_nav_draw(fb, 3); return;
    }
    if(s_page==SETTINGS_HOME_QUOTE){banner_editor_draw(fb);return;}
    if(banner_picker_page()){banner_picker_draw(fb);return;}
    if (s_page == SETTINGS_TEXT_EDIT) {
        ui_text_input_draw(fb,&s_text_input,
            s_home_quote_editor?UI_MSG("首页格言"):s_cloud_editor==2?UI_MSG("坚果云账号"):s_cloud_editor==3?UI_MSG("应用密码"):UI_MSG("状态栏签名"),
            s_home_quote_editor?UI_MSG("最多四行，超出请缩短后保存；留空隐藏"):s_cloud_editor?UI_MSG("应用密码独立于坚果云登录密码"):UI_MSG("状态栏中间显示，留空则隐藏"),
            NULL,UI_MSG("完成"),s_editor_notice);
        return;
    }
    if (s_page == SETTINGS_TIME_EDIT) {
        back_header(fb, UI_MSG("手动设置时间"));
        char zone_label[96];
        const app_time_zone_t zone = app_settings_time_zone();
        time_t candidate = time(NULL);
        (void)app_zone_to_utc(zone, time_editor_wall(), s_time_edit_offset, &candidate);
        ui_time_zone_label(zone, candidate, zone_label, sizeof(zone_label));
        ui_text_fixed_vc(fb, 36, UI_PAGE_Y(211), ui_text_fit_px(UI_TEXT_CAPTION, zone_label, 612, 52),
                         zone_label, EPD_DRAW_ALIGN_LEFT, false);
        static const char *const labels[] = {UI_MSG("年"), UI_MSG("月"), UI_MSG("日"), UI_MSG("时"), UI_MSG("分")};
        int values[] = {s_year, s_month, s_day, s_hour, s_minute};
        for (int i = 0; i < 5; ++i) {
            int x = 36 + i * 122;
            ui_text(fb, x + 52,UI_PAGE_Y(300), 24, labels[i], EPD_DRAW_ALIGN_CENTER, false);
            ui_draw_round_rect(fb, (EpdRect){x,UI_PAGE_Y(354), 106, 62}, 8, UI_GRAY_BLACK);
            ui_text_vc(fb, x + 53,UI_PAGE_Y(385), 30, "+", EPD_DRAW_ALIGN_CENTER, false);
            char value[8]; ui_snprintf(value, sizeof(value), i == 0 ? "%04d" : "%02d", values[i]);
            ui_text(fb, x + 53,UI_PAGE_Y(456), i == 0 ? 34 : 39, value, EPD_DRAW_ALIGN_CENTER, false);
            ui_draw_round_rect(fb, (EpdRect){x,UI_PAGE_Y(535), 106, 62}, 8, UI_GRAY_BLACK);
            ui_text_vc(fb, x + 53,UI_PAGE_Y(566), 30, "−", EPD_DRAW_ALIGN_CENTER, false);
        }
        ui_text(fb, 36,UI_PAGE_Y(649), 23, UI_MSG("点上方 + 或下方 − 调整数字"), EPD_DRAW_ALIGN_LEFT, false);
        ui_draw_button(fb, (EpdRect){36,UI_PAGE_Y(767), 612, 78}, UI_MSG("保存时间"), false);
        ui_draw_button(fb, (EpdRect){36,UI_PAGE_Y(874), 612, 78}, UI_MSG("取消"), false);
        if (s_notice[0])
            ui_text_fixed_vc(fb, 36, UI_PAGE_Y(1010), ui_text_fit_px(UI_TEXT_CAPTION, s_notice, 612, 58),
                             s_notice, EPD_DRAW_ALIGN_LEFT, false);
        return;
    }
    if (s_page == SETTINGS_WIFI) {
        back_header(fb, "WiFi");
        char ssid[33] = {0}; bool saved = false;
        (void)read_pico_transfer_get_saved_wifi(ssid, &saved);
        section(fb,UI_PAGE_Y(253), UI_MSG("已保存网络"));
        row(fb,UI_PAGE_Y(296), saved ? ssid : UI_MSG("尚未配置"), saved ? UI_MSG("已保存") : "");
        row(fb,UI_PAGE_Y(408), UI_MSG("连接或更改网络"), UI_MSG("前往传输  ›"));
        ui_text(fb, 54,UI_PAGE_Y(529), 21, UI_MSG("配网后可在日期与时间中进行 WiFi 对时。"), EPD_DRAW_ALIGN_LEFT, false);
        ui_nav_draw(fb, 3);
        return;
    }
    if (font_picker_page()) {
        s_font_names_shown = 0;
        s_font_names_settled = false;
        back_header(fb, s_page==SETTINGS_QUOTE_FONT?UI_MSG("首页文字字体"):UI_MSG("系统文字"));
        if (s_page == SETTINGS_SYSTEM_FONT) {
            for (int i = 0; i < 4; ++i) {
                EpdRect box = system_size_rect(i); bool active = i == system_size_index();
                epd_fill_circle(box.x+50,box.y+50,50,active?UI_NAV_ACTIVE_GRAY:UI_GRAY_WHITE,fb);
                epd_draw_circle(box.x+50,box.y+50,50,0x90,fb);
                ui_text_fixed_vc_gray(fb, box.x + box.width/2, box.y + box.height/2, ui_text_effective_px(UI_TEXT_BODY),
                                      (const char *const[]){"S","M","L","XL"}[i], EPD_DRAW_ALIGN_CENTER, active?15:0, active?(UI_NAV_ACTIVE_GRAY>>4):15);
            }
            ui_text_vc(fb,342,UI_PAGE_Y(210),UI_TEXT_TITLE,UI_MSG("字号"),EPD_DRAW_ALIGN_CENTER,false);
            ui_text_vc(fb,342,UI_PAGE_Y(405),UI_TEXT_TITLE,UI_MSG("字体"),EPD_DRAW_ALIGN_CENTER,false);
        } else {
            quote_font_size_draw(fb);
            ui_text_vc(fb,36,UI_PAGE_Y(405),UI_TEXT_BODY,UI_MSG("选择字体"),EPD_DRAW_ALIGN_LEFT,false);
            if(s_notice[0])ui_text_fixed_vc(fb,36,346,20,s_notice,EPD_DRAW_ALIGN_LEFT,false);
        }
        const char *selected = font_list_selected();
        int count = font_list_count();
        int first = s_font_page * font_list_rows();
        if(s_page==SETTINGS_SYSTEM_FONT&&ttf_font_picker_pending())
            ui_text_vc(fb,342,704,UI_TEXT_BODY,UI_MSG("正在检查字体…"),EPD_DRAW_ALIGN_CENTER,false);
        for (int slot = 0; slot < font_list_rows(); ++slot) {
            int item_index = first + slot;
            if (item_index >= count) break;
            EpdRect box = font_list_rect(slot);
            const ttf_font_item_t *item = font_list_item(item_index);
            bool active = item ? !strcmp(selected, item->path) : !selected[0];
            settings_option(fb,box,active);
            char label[TTF_FONT_NAME_MAX];
            ui_snprintf(label, sizeof(label), "%s", item ? system_font_label(item->path) :
                s_page==SETTINGS_QUOTE_FONT?quote_font_label(""):UI_MSG("思源黑体（内建）"));
            if (item && ttf_name_preview_draw(fb,item,ui_message(label),ui_text_effective_px(26),system_font_name_rect(box),
                                      active?0xe0:UI_GRAY_WHITE,false)) {
                s_font_names_shown |= 1u << slot;
                if (active) epd_fill_circle(609, box.y + box.height/2, 6, UI_GRAY_BLACK, fb);
                continue;
            }
            while (label[0] && ui_text_fixed_width_px(ui_text_effective_px(26), label) > box.width - 102) {
                size_t len = strlen(label) - 1;
                while (len && ((unsigned char)label[len] & 0xc0) == 0x80) --len;
                label[len] = 0;
            }
            if (item || !ui_draw_builtin_font_name(fb,system_font_name_rect(box),ui_text_effective_px(26),
                                           label,active?0xe0:UI_GRAY_WHITE))
                ui_text_vc(fb, 60, box.y + box.height/2, 26, label, EPD_DRAW_ALIGN_LEFT, false);
            if (active) epd_fill_circle(609, box.y + box.height/2, 6, UI_GRAY_BLACK, fb);
        }
        if(s_page==SETTINGS_QUOTE_FONT)ui_nav_draw_pager(fb,count,UI_MSG("项"),s_font_page,font_list_pages());
        else{
            ui_nav_draw_page_arrows(fb,SYSTEM_FONT_PAGER_Y,s_font_page,font_list_pages(),ui_text_effective_px(UI_TEXT_CAPTION));
            if (s_standard_font_entry)
                ui_draw_button(fb,standard_font_entry_rect(),UI_MSG("安装标准字库"),false);
        }
        ui_nav_draw(fb, s_page==SETTINGS_QUOTE_FONT?0:3);
        if (ui_standard_font_visible(STANDARD_FONT_SETTINGS)) ui_standard_font_draw(fb);
        return;
    }
    if(s_page==SETTINGS_WALLPAPER){
        back_header(fb,UI_MSG("锁屏壁纸"));
        const bool rotating=app_settings_wallpaper_rotating();
        for(int i=0;i<2;++i){
            EpdRect row={36,UI_PAGE_Y(236+i*190),612,170};settings_option(fb,row,i==rotating);
            ui_text_vc(fb,54,row.y+48,UI_TEXT_HEADING,i?UI_MSG("壁纸轮播"):UI_MSG("固定壁纸"),EPD_DRAW_ALIGN_LEFT,false);
            const char *value=i?(rotating?app_settings_wallpaper_path()+7:UI_MSG("选择 TF 卡中的图片文件夹")):(!rotating&&app_settings_wallpaper_path()[0]?strrchr(app_settings_wallpaper_path(),'/')+1:UI_MSG("选择单张图片或默认壁纸"));
            char label[288];ui_snprintf(label,sizeof(label),"%s",value);fit_value(label,510);
            ui_text_vc(fb,54,row.y+112,UI_TEXT_CAPTION,label,EPD_DRAW_ALIGN_LEFT,false);
            if(i==rotating)epd_fill_circle(612,row.y+48,6,UI_GRAY_BLACK,fb);
        }
        const char *cover=app_settings_reading_cover_path();
        EpdRect cover_row={36,UI_PAGE_Y(616),612,170};
        settings_option(fb,cover_row,*cover!=0);
        ui_text_vc(fb,54,cover_row.y+48,UI_TEXT_HEADING,UI_MSG("透明书封"),EPD_DRAW_ALIGN_LEFT,false);
        char label[288];ui_snprintf(label,sizeof(label),"%s",*cover?strrchr(cover,'/')+1:UI_MSG("未启用"));
        fit_value(label,510);
        ui_text_vc(fb,54,cover_row.y+112,UI_TEXT_CAPTION,label,EPD_DRAW_ALIGN_LEFT,false);
        if(*cover)epd_fill_circle(612,cover_row.y+48,6,UI_GRAY_BLACK,fb);
        if(rotating){
            ui_text(fb,54,UI_PAGE_Y(822),UI_TEXT_CAPTION,UI_MSG("每次休眠随机更换，多张图片连续不重复"),EPD_DRAW_ALIGN_LEFT,false);
            ui_text(fb,54,UI_PAGE_Y(866),UI_TEXT_CAPTION,UI_MSG("包含所选文件夹中的子文件夹"),EPD_DRAW_ALIGN_LEFT,false);
        }
        ui_text(fb,54,UI_PAGE_Y(rotating?910:822),UI_TEXT_CAPTION,UI_MSG("JPG / JPEG / PNG · 单张不超过 2 MB"),EPD_DRAW_ALIGN_LEFT,false);
        ui_text(fb,54,UI_PAGE_Y(rotating?954:866),UI_TEXT_CAPTION,UI_MSG("透明书封仅在书籍或文档阅读锁屏时显示"),EPD_DRAW_ALIGN_LEFT,false);
        if(s_notice[0])ui_text(fb,54,UI_PAGE_Y(998),UI_TEXT_CAPTION,s_notice,EPD_DRAW_ALIGN_LEFT,false);
        ui_nav_draw(fb,3);return;
    }



    if (time_zone_page()) { time_zone_draw(fb); return; }
    if (s_page == SETTINGS_TIME) { draw_time_settings(fb); return; }
    if(s_page==SETTINGS_IDLE_SLEEP){
        back_header(fb,UI_MSG("自动休眠"));
        ui_text_vc(fb,36,UI_PAGE_Y(232),UI_TEXT_CAPTION,UI_MSG("多久不操作后进入休眠"),EPD_DRAW_ALIGN_LEFT,false);
        for(int i=0;i<6;++i){EpdRect r=idle_sleep_rect(i);
            ui_text_vc(fb,54,r.y+r.height/2,UI_TEXT_BODY,idle_sleep_labels[i],EPD_DRAW_ALIGN_LEFT,false);
            if(app_settings_idle_sleep_minutes()==idle_sleep_minutes[i])epd_fill_circle(617,r.y+r.height/2,7,UI_GRAY_BLACK,fb);
            epd_fill_rect((EpdRect){36,r.y+r.height,612,2},UI_GRAY_ITEM_LINE,fb);
        }
        ui_nav_draw(fb,3);return;
    }
    if (s_page == SETTINGS_POWER_SLEEP) {
        back_header(fb, UI_MSG("关机睡眠"));
        section(fb,UI_PAGE_Y(248), UI_MSG("选择电源菜单中“关机”的方式"));
#if defined(IFINK_WAKE_TIMING_TEST) || defined(IFINK_SHORT_STAGED_SLEEP)
        const char *staged = app_settings_language() == APP_LANGUAGE_EN
            ? "Sleep, then power off after 1 minute" : "先浅睡，1 分钟后深睡";
#else
        const char *staged = UI_MSG("先浅睡，10 分钟后深睡");
#endif
        const char *labels[] = {UI_MSG("彻底关机"), staged};
        const char *details[] = {UI_MSG("完全断电，长按电源键开机"),
                                 UI_MSG("锁屏画面保留；深睡后短按电源键开机")};
        for (int i = 0; i < 2; ++i) {
            EpdRect box = {36,UI_PAGE_Y(300 + i * 154), 612, 132};
            bool active = app_settings_staged_shutdown() == (i == 1);
            settings_option(fb,box,active);
            ui_text(fb, 64, box.y + 23, 29, labels[i], EPD_DRAW_ALIGN_LEFT, false);
            ui_text(fb, 64, box.y + 79, 20, details[i], EPD_DRAW_ALIGN_LEFT, false);
            if (active) epd_fill_circle(609, box.y + 66, 8, UI_GRAY_BLACK, fb);
        }
        settings_divider(fb,UI_PAGE_Y(640),36,612);section(fb,UI_PAGE_Y(656),UI_MSG("自动休眠"));
        row(fb,UI_PAGE_Y(714),UI_MSG("无操作后休眠"),idle_sleep_label());
        ui_text_vc(fb,54,UI_PAGE_Y(866),UI_TEXT_CAPTION,UI_MSG("无操作时自动锁屏并休眠"),EPD_DRAW_ALIGN_LEFT,false);
        ui_text_vc(fb,54,UI_PAGE_Y(910),UI_TEXT_CAPTION,UI_MSG("传输期间暂停计时"),EPD_DRAW_ALIGN_LEFT,false);
        ui_nav_draw(fb, 3);
        return;
    }
    if (s_page == SETTINGS_BOOT) {
        back_header(fb, UI_MSG("电脑刷机"));
        settings_region(fb,(EpdRect){36,UI_PAGE_Y(254), 612, 298});
        ui_text(fb, 60,UI_PAGE_Y(288), 29, UI_MSG("进入 BOOT 模式"), EPD_DRAW_ALIGN_LEFT, false);
        ui_text(fb, 60,UI_PAGE_Y(350), 22, UI_MSG("用于官网完整刷机或故障恢复"), EPD_DRAW_ALIGN_LEFT, false);
        ui_draw_button(fb, (EpdRect){60,UI_PAGE_Y(438), 564, 78}, s_boot_pending ? UI_MSG("正在进入") : UI_MSG("进入 BOOT 模式"), false);
        ui_text(fb, 48,UI_PAGE_Y(620), 22, UI_MSG("请用 USB 连接电脑，再打开官网刷机页"), EPD_DRAW_ALIGN_LEFT, false);
        ui_nav_draw(fb, 3); return;
    }

    if (s_page == SETTINGS_CONFIG) {
        settings_draw_config(fb);
        return;
    }
}

static void on_enter(app_ctx_t *ctx) {
    (void)ctx;
    quote_preview_clear();s_banner_draft_ready=content_banner_load_checked(&s_banner_draft)==ESP_OK;
    s_quote_px=s_banner_draft_ready?s_banner_draft.quote_px:96;s_quote_dragging=false;s_banner_height_drag=0;s_quote_committed=false;
    s_notice[0] = 0;
    if(!s_banner_draft_ready)strlcpy(s_notice,UI_MSG("设置读取失败，请重新进入后重试"),sizeof(s_notice));
    s_page = s_cloud_requested?SETTINGS_CLOUD:SETTINGS_MAIN;s_cloud_requested=false;s_cloud_editor=0;
    if (s_onedrive_requested) onedrive_settings_open();
    s_onedrive_requested = false;
    s_main_group = SETTINGS_PERSONAL;
    s_main_page = s_font_page = s_cloud_scroll = 0;
    s_scroll_drag_consumed = s_content_present_pending = false;
    app_files_wallpaper_close();banner_picker_clear();s_status_notice_only=false;
    s_sync_pending = s_sync_active = s_boot_pending = false;
    s_config_confirm = false;
    s_config_feedback = CONFIG_ACTION_COUNT;
    s_reset_confirm = false;
    s_boot_pending = s_local_pending = s_upgrade_restart = false;
    s_upgrade_confirm = false;
    s_online_pending=s_online_confirm=false;s_online_seen=0;s_online_drawn_valid=s_online_progress_only=false;s_online_drawn_at=s_online_reboot_at=0;
    s_home_quote_editor=false;
    s_banner_from_home=s_home_quote_requested;
    if(s_home_quote_requested){s_home_quote_requested=false;if(s_banner_draft_ready){s_page=SETTINGS_HOME_QUOTE;quote_preview_prepare(s_quote_px,false);}}
    if (ui_standard_font_visible(STANDARD_FONT_SETTINGS)) system_font_picker_open();
    if (ui_dictionary_catalog_visible()) {
        s_page = SETTINGS_DICTIONARY;
        s_main_group = SETTINGS_DEVICE;
    }
    if (ui_standard_font_visible(STANDARD_INPUT_SETTINGS)) {
        s_page = SETTINGS_INPUT;
        s_main_group = SETTINGS_DEVICE;
    }
}

static app_redraw_t on_tick(app_ctx_t *ctx) {
    if (s_page != SETTINGS_TIME && (s_sync_pending || s_sync_active)) {
        app_time_service_stop();
        s_sync_pending = s_sync_active = false;
        s_notice[0] = 0;
    }
#ifdef IFINK_BLE_PAGER
    if (s_page == SETTINGS_BLE_PAGER) return ble_pager_tick(ctx);
#endif
    if (cloud_settings_page()) {
        read_pico_transfer_service_poll();
        if (s_page == SETTINGS_NUTSTORE_FOLDERS && ui_nav_notice_tick(ctx->now_ms))
            return APP_REDRAW_PAGE;
        cloud_status_t status;
        cloud_get_status(&status);
        if (status.revision != s_cloud_settings_seen && ctx->now_ms - s_cloud_settings_drawn_at >= 1000) {
            s_cloud_settings_seen = status.revision;
            s_cloud_settings_drawn_at = ctx->now_ms;
            return APP_REDRAW_PAGE;
        }
    }
    if (s_page == SETTINGS_INPUT) {
        if (ui_nav_notice_tick(ctx->now_ms)) {
            s_status_notice_only = true;
            return APP_REDRAW_AREA;
        }
        return ui_standard_font_tick(ctx);
    }
    if (s_page == SETTINGS_DICTIONARY) {
        if (ui_nav_notice_tick(ctx->now_ms)) {
            s_status_notice_only = true;
            return APP_REDRAW_AREA;
        }
        return ui_dictionary_catalog_tick(ctx);
    }
    if (ui_standard_font_visible(STANDARD_FONT_SETTINGS)) {
        app_redraw_t redraw = ui_standard_font_tick(ctx);
        if (redraw == APP_REDRAW_PAGE) {
            bool show_entry = standard_font_file() != STANDARD_FONT_PRESENT;
            if (s_standard_font_entry != show_entry) s_font_page = 0;
            s_standard_font_entry = show_entry;
        }
        return redraw;
    }
    if(wallpaper_picker_page()){app_redraw_t r=app_files_wallpaper_tick(ctx);if(r==APP_REDRAW_AREA)s_status_notice_only=true;return r;}
    if(ui_nav_notice_tick(ctx->now_ms)){s_status_notice_only=true;return APP_REDRAW_AREA;}
    if(banner_picker_page())return banner_picker_tick(ctx);
    if (font_picker_page()) {
        if (s_page==SETTINGS_SYSTEM_FONT && ttf_font_picker_pending()) {
            if(ctx->consumed||ctx->pressed||ctx->released||(ctx->touch&&ctx->touch->touched))
                return APP_REDRAW_NONE;
            return ttf_font_picker_step()?APP_REDRAW_PAGE:APP_REDRAW_NONE;
        }
        if (s_page==SETTINGS_QUOTE_FONT && strcmp(s_quote_system_font.path,quote_system_font_path())) {
            quote_font_select_page(quote_system_font_path());
            return APP_REDRAW_PAGE;
        }
        return settings_font_preview_tick(ctx);
    }
    if(s_page==SETTINGS_ONLINE_UPDATE){
        if(s_online_pending){s_online_pending=false;(void)if_update_check_all();}
        if_update_poll();if_update_status_t status;if_update_get_status(&status);
        if(status.state==IF_UPDATE_READY&&!status.busy){
            if(!s_online_reboot_at)s_online_reboot_at=ctx->now_ms+1500;
            else if(ctx->now_ms>=s_online_reboot_at){esp_restart();return APP_REDRAW_NONE;}
        }
        return online_status_redraw(ctx->now_ms,&status);
    }
    if(s_page==SETTINGS_HOME_QUOTE&&!s_quote_preview&&!s_quote_preview_attempted){quote_preview_prepare(s_banner_draft.quote_px,false);return APP_REDRAW_PAGE;}
    (void)ctx;
    if (s_page == SETTINGS_BATTERY) {
        const pmu_snapshot_t *p = read_pico_pmu_get();
        size_t n=0; const battery_sample_t *history=battery_history_samples(&n);
        uint32_t at=n?history[n-1].at:0;
        int percent=pmu_battery_percent(p); bool charging=pmu_battery_charging(p);
        if(percent!=s_battery_percent || charging!=s_battery_charging || at!=s_battery_at) {
            s_battery_percent=percent; s_battery_charging=charging; s_battery_at=at;
            return APP_REDRAW_PAGE;
        }
        return APP_REDRAW_NONE;
    }
    if (s_boot_pending) {
        s_boot_pending = false;
        if (app_book_flush_pending() != ESP_OK) {
            ui_nav_notice_show(UI_MSG("保存失败，请重试"),ctx->now_ms);
            return APP_REDRAW_PAGE;
        }
        pmu_selftest_prepare_powerdown();
        uint8_t req[2] = {0, 0};
        esp_err_t error = read_pico_pmu_cmd(PMU_CMD_HOST_REQUEST_RESET, req, sizeof(req));
        if (error != ESP_OK) ESP_LOGW(TAG, "BOOT PMU notice: %s", esp_err_to_name(error));
        REG_WRITE(RTC_CNTL_OPTION1_REG, RTC_CNTL_FORCE_DOWNLOAD_BOOT);
        esp_restart(); return APP_REDRAW_NONE;
    }
    if (s_upgrade_restart) { s_upgrade_restart = false; esp_restart(); return APP_REDRAW_NONE; }
    if (s_page == SETTINGS_UPGRADE) {
        if (s_local_pending) {
            s_local_pending = false;
            if (pico_ota_boot_unconfirmed()) {
                ui_snprintf(s_upgrade_notice,sizeof(s_upgrade_notice),"%s",UI_MSG("固件启动未确认"));
                return APP_REDRAW_PAGE;
            }
            if (app_book_flush_pending() != ESP_OK) {
                ui_snprintf(s_upgrade_notice,sizeof(s_upgrade_notice),"%s",UI_MSG("保存失败，请重试"));
                return APP_REDRAW_PAGE;
            }
            if (!pager_radio_idle()) {
                ui_snprintf(s_upgrade_notice,sizeof(s_upgrade_notice),"%s",UI_MSG("蓝牙尚未停止，请重试"));
                return APP_REDRAW_PAGE;
            }
            esp_err_t error = pico_ota_install(PICO_OTA_UPDATE_PATH, s_upgrade_notice, sizeof(s_upgrade_notice));
            s_upgrade_restart = error == ESP_OK;
            return APP_REDRAW_PAGE;
        }
        return APP_REDRAW_NONE;
    }
    if (!s_sync_pending && !s_sync_active)
        return s_page == SETTINGS_TIME && s_time_drawn_sync != app_time_service_last_sync()
            ? APP_REDRAW_PAGE : APP_REDRAW_NONE;
    uint32_t utc = 0;
    esp_err_t err;
    if (s_sync_pending) {
        s_sync_pending = false;
        err = pager_radio_idle() ? app_time_service_manual_begin(ctx->now_ms) : ESP_ERR_INVALID_STATE;
        if (err == ESP_OK) {
            s_sync_active = true;
            return APP_REDRAW_NONE;
        }
    } else {
        err = app_time_service_manual_poll(ctx->now_ms,&utc);
        if (err == ESP_ERR_NOT_FINISHED) return APP_REDRAW_NONE;
        s_sync_active = false;
    }
    const char *notice = err == ESP_OK ? UI_MSG("WiFi 对时完成，内部时钟已接管") :
        utc ? UI_MSG("已获取网络时间，内部时钟写入失败") :
        err == ESP_ERR_NOT_FOUND ? UI_MSG("请先在 WiFi 设置中配置网络") :
        err == ESP_ERR_INVALID_STATE ? UI_MSG("WiFi 尚未连接，请稍后再试") :
        err == ESP_ERR_TIMEOUT ? UI_MSG("网络对时超时，请检查网络后重试") :
        UI_MSG("网络对时失败，请检查网络后重试");
    ui_snprintf(s_notice, sizeof(s_notice), "%s", notice);
    return APP_REDRAW_PAGE;
}

static app_redraw_t cancel_profile_editor(void) {
    ui_text_input_clear(&s_text_input);
    memset(s_editor,0,sizeof(s_editor));
    if (s_home_quote_editor) {
        s_home_quote_editor=false;
        s_page=SETTINGS_HOME_QUOTE;
        quote_preview_prepare(s_banner_draft.quote_px,false);
    } else s_page=editor_return_page();
    return APP_REDRAW_PAGE;
}
static app_redraw_t profile_editor_gesture(app_ctx_t *ctx,const ui_gesture_event_t *ev) {
    ui_input_result_t result=ui_text_input_gesture(&s_text_input,ev);
    if(result==UI_INPUT_NONE)return APP_REDRAW_NONE;
    if(result==UI_INPUT_CANCEL)return cancel_profile_editor();
    if(result==UI_INPUT_CHANGED){s_editor_notice[0]=0;return APP_REDRAW_AREA;}
    if(s_home_quote_editor){
        content_banner_config_t next=s_banner_draft;strlcpy(next.text,s_editor,sizeof(next.text));
        if(!banner_preview_apply(&next,true)){strlcpy(s_editor_notice,UI_MSG("文字最多四行，请缩短内容或缩小字号"),sizeof(s_editor_notice));return APP_REDRAW_PAGE;}
        ui_text_input_clear(&s_text_input);s_home_quote_editor=false;s_page=SETTINGS_HOME_QUOTE;return APP_REDRAW_PAGE;
    }
    if(s_cloud_editor){
        cloud_config_t cfg;
        if(cloud_config_load_checked(&cfg)!=ESP_OK){strlcpy(s_editor_notice,UI_MSG("设置读取失败，请重试"),sizeof(s_editor_notice));return APP_REDRAW_PAGE;}
        if(s_cloud_editor==2){if(strcmp(cfg.account,s_editor))memset(cfg.password,0,sizeof(cfg.password));strlcpy(cfg.account,s_editor,sizeof(cfg.account));}
        else if(s_editor[0])ui_snprintf(cfg.password,sizeof(cfg.password),"%s",s_editor);
        esp_err_t e=cloud_config_save(&cfg);memset(cfg.password,0,sizeof(cfg.password));
        if(e!=ESP_OK){ui_snprintf(s_editor_notice,sizeof(s_editor_notice),"%s",e==ESP_ERR_NOT_SUPPORTED?UI_MSG("模拟器请使用页面下方连接配置"):UI_MSG("内容无效或保存失败"));return APP_REDRAW_PAGE;}
        memset(s_editor,0,sizeof(s_editor));s_page=SETTINGS_CLOUD;return APP_REDRAW_PAGE;
    }
    esp_err_t signature_error=app_settings_set_status_signature(s_editor);
    const char *saved = app_settings_status_signature();
    if (signature_error!=ESP_OK||strcmp(saved, s_editor)) {
        ui_snprintf(s_editor_notice, sizeof(s_editor_notice), UI_MSG("保存失败，请重试"));
        return APP_REDRAW_PAGE;
    }
    s_page = editor_return_page();
    return APP_REDRAW_PAGE;
}

// 手指越过阈值就推进至少三行；一轮拖动只刷新一次，松手不再重复滚动。
// Advance at least three rows on crossing the drag threshold; refresh once per drag, without repeating on release.
static app_redraw_t scroll_gesture(const ui_gesture_event_t *ev, int *offset, int limit, bool *handled) {
    *handled = ev->type != UI_GESTURE_TAP || s_scroll_drag_consumed;
    if (ev->type == UI_GESTURE_PRESS) {
        s_scroll_drag_consumed = false;
        return APP_REDRAW_NONE;
    }
    if (ev->type == UI_GESTURE_TAP || ev->type == UI_GESTURE_CANCEL) {
        s_scroll_drag_consumed = false;
        return APP_REDRAW_NONE;
    }
    if (ev->type != UI_GESTURE_MOVE && ev->type != UI_GESTURE_SWIPE_U && ev->type != UI_GESTURE_SWIPE_D)
        return APP_REDRAW_NONE;
    if (ev->y0 < UI_PAGE_Y(190) || ev->y0 >= UI_NAV_TOP)
        return APP_REDRAW_NONE;
    if (s_scroll_drag_consumed) {
        if (ev->type != UI_GESTURE_MOVE) s_scroll_drag_consumed = false;
        return APP_REDRAW_NONE;
    }
    int dy = (int)ev->y - ev->y0, dx = (int)ev->x - ev->x0;
    int distance = abs(dy);
    if (ev->type == UI_GESTURE_MOVE && (distance < 108 || distance <= abs(dx))) return APP_REDRAW_NONE;
    int step = distance < 204 ? 204 : distance > 450 ? 450 : distance;
    bool up = ev->type == UI_GESTURE_SWIPE_U || (ev->type == UI_GESTURE_MOVE && dy < 0);
    int next = *offset + (up ? step : -step);
    if (limit < 0) limit = 0;
    if (next < 0) next = 0;
    if (next > limit) next = limit;
    if (ev->type == UI_GESTURE_MOVE) s_scroll_drag_consumed = true;
    if (next == *offset) return APP_REDRAW_NONE;
    *offset = next;
    s_content_present_pending = true;
    return APP_REDRAW_AREA;
}

static bool settings_exit_blocked(void) {
    if (s_page == SETTINGS_UPGRADE) return s_local_pending || s_upgrade_restart;
    if (s_page == SETTINGS_BOOT) return s_boot_pending;
    if (s_page != SETTINGS_ONLINE_UPDATE) return false;
    if_update_status_t status;
    if_update_get_status(&status);
    return status.state == IF_UPDATE_DOWNLOADING || status.state == IF_UPDATE_VERIFYING ||
           status.state == IF_UPDATE_READY;
}

static app_redraw_t settings_list_redraw(void) {
    s_content_present_pending = true;
    return APP_REDRAW_AREA;
}

static app_redraw_t settings_list_turn(int direction) {
    int next = settings_list_page() + direction;
    if (next < 0 || next >= settings_list_pages()) return APP_REDRAW_NONE;
    s_main_page = next;
    return settings_list_redraw();
}

static bool settings_tapped(EpdRect rect, const ui_gesture_event_t *ev) {
    return ui_rect_hit(rect, ev->x0, ev->y0) && ui_rect_hit(rect, ev->x, ev->y);
}

static app_redraw_t settings_reset_gesture(const ui_gesture_event_t *ev) {
    if (ev->type != UI_GESTURE_TAP) return APP_REDRAW_NONE;
    ui_action_card_t card = settings_reset_card();
    if (settings_tapped(ui_nav_action_button(0, 2), ev)) {
        s_reset_confirm = false;
        s_config_feedback = CONFIG_RESET;
        if_update_status_t update;
        if_update_get_status(&update);
        cloud_status_t cloud;
        cloud_get_status(&cloud);
        if (usb_storage_active() || cloud.busy || update.busy || update.state == IF_UPDATE_READY ||
            standard_font_status().busy || input_dictionary_status().busy ||
            !pager_radio_idle() || !read_pico_transfer_try_stop_if_idle()) {
            ui_snprintf(s_notice, sizeof(s_notice), "%s", UI_MSG("请先结束正在进行的操作"));
        } else if (app_book_flush_pending() != ESP_OK) {
            ui_snprintf(s_notice, sizeof(s_notice), "%s", UI_MSG("保存失败，请重试"));
        } else if (app_settings_reset_nvs() == ESP_OK) {
            esp_restart();
        } else {
            ui_snprintf(s_notice, sizeof(s_notice), "%s", UI_MSG("重置失败，请重试"));
        }
        return APP_REDRAW_PAGE;
    }
    if (settings_tapped(ui_nav_action_button(1, 2), ev) || settings_tapped(card.close, ev) ||
        (ev->y0 < card.top && ev->y < card.top) ||
        (ev->y0 >= UI_NAV_TOP && ev->y >= UI_NAV_TOP)) {
        s_reset_confirm = false;
        return APP_REDRAW_PAGE;
    }
    return APP_REDRAW_NONE;
}

static app_redraw_t settings_item_open(app_ctx_t *ctx, setting_id_t id) {
    switch (id) {
#ifdef IFINK_BLE_PAGER
    case SETTING_BLE_PAGER:
        s_page = SETTINGS_BLE_PAGER;
        s_ble_page = 0;
        s_ble_drawn_at = 0;
        s_ble_action_error = read_pico_ble_pager_init();
        break;
#endif
    case SETTING_INPUT:
        s_page = SETTINGS_INPUT;
        ui_standard_font_open(STANDARD_INPUT_SETTINGS);
        break;
    case SETTING_DICTIONARY:
        s_page = SETTINGS_DICTIONARY;
        ui_dictionary_catalog_open();
        break;
    case SETTING_TEXT:
        system_font_picker_open();
        break;
    case SETTING_LANGUAGE: {
        app_language_t language = app_settings_language() == APP_LANGUAGE_ZH ? APP_LANGUAGE_EN : APP_LANGUAGE_ZH;
        if (app_settings_set_language(language) != ESP_OK)
            ui_snprintf(s_notice, sizeof(s_notice), UI_MSG("保存失败，请重试"));
        else app_font_activate_system();
        break;
    }
    case SETTING_SIGNATURE:
        profile_editor_open(true);
        break;
    case SETTING_WALLPAPER:
        s_page = SETTINGS_WALLPAPER;
        break;
    case SETTING_BANNER:
        quote_preview_clear();
        s_banner_draft_ready = content_banner_load_checked(&s_banner_draft) == ESP_OK;
        if (!s_banner_draft_ready) {
            strlcpy(s_notice, UI_MSG("设置读取失败，请重试"), sizeof(s_notice));
            break;
        }
        s_quote_px = s_banner_draft.quote_px;
        s_quote_committed = s_banner_from_home = false;
        s_notice[0] = 0;
        s_page = SETTINGS_HOME_QUOTE;
        quote_preview_prepare(s_quote_px, false);
        break;
    case SETTING_WIFI: {
        extern const app_desc_t app_transfer;
        app_transfer_request_wifi_setup();
        ctx->request_app = &app_transfer;
        return APP_REDRAW_NONE;
    }
    case SETTING_ONEDRIVE:
        onedrive_settings_open();
        break;
    case SETTING_CLOUD:
        s_page = SETTINGS_CLOUD;
        s_cloud_scroll = 0;
        s_notice[0] = 0;
        break;
    case SETTING_TIME:
        s_notice[0] = 0;
        s_page = SETTINGS_TIME;
        break;
    case SETTING_HOME_REFRESH:
        app_settings_set_home_full_refresh(!app_settings_home_full_refresh());
        return settings_list_redraw();
    case SETTING_SLEEP:
        s_page = SETTINGS_POWER_SLEEP;
        break;
    case SETTING_BATTERY:
        s_battery_week = false;
        s_page = SETTINGS_BATTERY;
        break;
    case SETTING_FIRMWARE:
        s_page = SETTINGS_FIRMWARE_INFO;
        s_notice[0] = 0;
        break;
    case SETTING_BACKUP:
        s_page = SETTINGS_CONFIG;
        s_config_confirm = false;
        s_config_feedback = CONFIG_ACTION_COUNT;
        s_notice[0] = 0;
        break;
    case SETTING_BOOT:
        s_boot_pending = false;
        s_page = SETTINGS_BOOT;
        break;
    }
    return APP_REDRAW_PAGE;
}

static app_redraw_t settings_main_tap(app_ctx_t *ctx, const ui_gesture_event_t *ev) {
    for (settings_group_t i = SETTINGS_PERSONAL; i < SETTINGS_GROUP_COUNT; ++i) {
        if (!settings_tapped(settings_group_rect(i), ev)) continue;
        if (i == s_main_group) return APP_REDRAW_NONE;
        s_main_group = i;
        s_main_page = 0;
        return settings_list_redraw();
    }
    for (int direction = -1; direction <= 1; direction += 2)
        if (settings_tapped(ui_nav_page_arrow_rect(direction, SETTINGS_LIST_PAGER_Y), ev))
            return settings_list_turn(direction);

    int rows = settings_list_rows();
    int row_height = SETTINGS_LIST_ROW_H;
    int first = settings_list_page() * rows;
    for (int row = 0; row < rows && first + row < settings_groups[s_main_group].count; ++row)
        if (settings_tapped(settings_list_row_rect(row, row_height), ev))
            return settings_item_open(ctx, settings_groups[s_main_group].items[first + row].id);
    return APP_REDRAW_NONE;
}

static app_redraw_t on_gesture(app_ctx_t *ctx, const ui_gesture_event_t *ev) {
#ifdef IFINK_BLE_PAGER
    if (s_page == SETTINGS_BLE_PAGER) return ble_pager_gesture(ctx,ev);
#endif
    if (cloud_settings_page()) return cloud_settings_gesture(ctx, ev);
    if (s_page == SETTINGS_CONFIG && s_reset_confirm) return settings_reset_gesture(ev);
    if (s_page == SETTINGS_INPUT) {
        if (ev->type == UI_GESTURE_TAP && !input_dictionary_status().busy &&
            !ui_input_dictionary_wifi_pending()) {
            int tab = ui_nav_hit(ev->x0,ev->y0);
            if (tab >= 0 && tab != 3 && tab == ui_nav_hit(ev->x,ev->y)) {
                ui_nav_request(ctx,tab);
                return APP_REDRAW_NONE;
            }
        }
        app_redraw_t redraw = ui_standard_font_gesture(ctx,ev);
        if (!ui_standard_font_visible(STANDARD_INPUT_SETTINGS)) s_page = SETTINGS_MAIN;
        return redraw;
    }
    if (s_page == SETTINGS_DICTIONARY) {
        if (ev->type == UI_GESTURE_TAP && !standard_font_status().busy &&
            !ui_dictionary_catalog_wifi_pending()) {
            int tab = ui_nav_hit(ev->x0,ev->y0);
            if (tab >= 0 && tab != 3 && tab == ui_nav_hit(ev->x,ev->y)) {
                ui_nav_request(ctx,tab);
                return APP_REDRAW_NONE;
            }
        }
        app_redraw_t redraw = ui_dictionary_catalog_gesture(ctx,ev);
        if (!ui_dictionary_catalog_visible()) s_page = SETTINGS_MAIN;
        return redraw;
    }
    if (ui_standard_font_visible(STANDARD_FONT_SETTINGS))
        return ui_standard_font_gesture(ctx,ev);
    if(wallpaper_picker_page())return wallpaper_picker_result(app_files_wallpaper_gesture(ctx,ev));
    if(s_page==SETTINGS_ONLINE_UPDATE){
        if(ev->type!=UI_GESTURE_TAP)return APP_REDRAW_NONE;
        int tab=ui_nav_hit(ev->x0,ev->y0);
        if(settings_close_hit(ev)||tab>=0){
            if (settings_exit_blocked()) return APP_REDRAW_NONE;
            if (s_online_confirm && tab < 0) { s_online_confirm=false; return APP_REDRAW_AREA; }
            online_close();s_online_pending=s_online_confirm=false;
            if(tab>=0)ui_nav_request(ctx,tab);else s_page=SETTINGS_FIRMWARE_INFO;
            return APP_REDRAW_PAGE;
        }
        if_update_status_t status;if_update_get_status(&status);
        for(int i=0;i<IF_UPDATE_CHANNEL_COUNT;++i){
            if_update_channel_t channel=(if_update_channel_t)i;
            if(online_offer_selectable(&status,channel)&&ui_rect_hit(online_channel_rect(channel),ev->x0,ev->y0)){
                s_online_channel=channel;s_online_confirm=true;
                return APP_REDRAW_AREA;
            }
        }
        if(s_online_confirm){
            bool confirm=ui_rect_hit(online_confirm_rect(true),ev->x0,ev->y0);
            if(confirm&&status.busy)return APP_REDRAW_NONE;
            if(confirm||ui_rect_hit(online_confirm_rect(false),ev->x0,ev->y0)){
                s_online_confirm=false;
                if(confirm&&online_offer_selectable(&status,s_online_channel)) {
                    if (pico_ota_boot_unconfirmed()) {
                        ui_nav_notice_show(UI_MSG("固件启动未确认"),ctx->now_ms);
                        return APP_REDRAW_PAGE;
                    }
                    if(app_book_flush_pending()!=ESP_OK) {
                        ui_nav_notice_show(UI_MSG("保存失败，请重试"),ctx->now_ms);
                        return APP_REDRAW_PAGE;
                    }
                    if (!pager_radio_idle()) {
                        ui_nav_notice_show(UI_MSG("蓝牙尚未停止，请重试"),ctx->now_ms);
                        return APP_REDRAW_PAGE;
                    }
                    (void)if_update_install_channel(s_online_channel);
                }
                return APP_REDRAW_AREA;
            }
        }else if(!s_online_pending&&!status.busy&&status.state!=IF_UPDATE_READY&&
                 ui_rect_hit(online_stats_rect(),ev->x0,ev->y0)){
            s_online_stats_save_failed=ota_stats_set_enabled(!ota_stats_enabled())!=ESP_OK;
            s_online_progress_only=false;
            return APP_REDRAW_AREA;
        }else if(ui_rect_hit(online_action_rect(),ev->x0,ev->y0)){
            if(s_online_pending||status.state==IF_UPDATE_VERIFYING)return APP_REDRAW_NONE;
            if(status.busy)online_close();
            else if(status.state==IF_UPDATE_READY){esp_restart();return APP_REDRAW_NONE;}
            else (void)if_update_check_all();
            return APP_REDRAW_AREA;
        }
        return APP_REDRAW_NONE;
    }
    if (s_page == SETTINGS_BOOT) {
        if (ev->type != UI_GESTURE_TAP || s_boot_pending) return APP_REDRAW_NONE;
        if (settings_close_hit(ev)) { s_page = SETTINGS_MAIN; return APP_REDRAW_PAGE; }
        if (ui_rect_hit((EpdRect){60,UI_PAGE_Y(438), 564, 78}, ev->x0, ev->y0)) { s_boot_pending = true; return APP_REDRAW_PAGE; }
        int tab = ui_nav_hit(ev->x0, ev->y0);
        if (tab >= 0) ui_nav_request(ctx, tab);
        return APP_REDRAW_NONE;
    }
    if (s_page == SETTINGS_UPGRADE) {
        if (ev->type != UI_GESTURE_TAP || s_local_pending || s_upgrade_restart) return APP_REDRAW_NONE;
        int y = ev->y0;
        if (settings_close_hit(ev)) {
            if (s_upgrade_confirm) s_upgrade_confirm = false; else s_page = SETTINGS_FIRMWARE_INFO;
            return APP_REDRAW_PAGE;
        }
        int tab = ui_nav_hit(ev->x0, y);
        if (tab >= 0) { s_upgrade_confirm = false; ui_nav_request(ctx, tab); return APP_REDRAW_NONE; }
        if (y >= UI_PAGE_Y(613) && y < UI_PAGE_Y(677) && ev->x0 >= 60 && ev->x0 < 624) {
            if (s_upgrade_confirm) { s_upgrade_confirm = false; if (ev->x0 >= 364) s_local_pending = true; }
            else { (void)pico_ota_inspect(PICO_OTA_UPDATE_PATH, &s_local_update); s_upgrade_confirm = s_local_update.ready; if (!s_local_update.ready) ui_snprintf(s_upgrade_notice,sizeof(s_upgrade_notice),"%s",s_local_update.message); }
            return APP_REDRAW_PAGE;
        }
        return APP_REDRAW_NONE;
    }
    if(s_page==SETTINGS_HOME_QUOTE){
        if(!s_banner_draft_ready){s_page=SETTINGS_MAIN;strlcpy(s_notice,UI_MSG("设置读取失败，请重新进入后重试"),sizeof(s_notice));return APP_REDRAW_PAGE;}
        return banner_editor_gesture(ctx,ev);
    }
    if(banner_picker_page())return banner_picker_gesture(ctx,ev);
    if(s_page==SETTINGS_QUOTE_FONT){bool handled;app_redraw_t redraw=quote_slider_gesture(ev,&handled);if(handled)return redraw;}
    if(s_page==SETTINGS_QUOTE_FONT&&ev->type==UI_GESTURE_TAP&&settings_close_hit(ev)){s_page=SETTINGS_HOME_QUOTE;return APP_REDRAW_PAGE;}
    if (s_page == SETTINGS_TEXT_EDIT) return profile_editor_gesture(ctx,ev);
    if (s_page == SETTINGS_CLOUD) {
        bool handled;app_redraw_t redraw=scroll_gesture(ev,&s_cloud_scroll,cloud_scroll_limit(),&handled);
        if(handled)return redraw;
    }
    if (font_picker_page() &&
        (ev->type == UI_GESTURE_SWIPE_U || ev->type == UI_GESTURE_SWIPE_D)) {
        if(!font_list_turn(ev->type==UI_GESTURE_SWIPE_U?1:-1))return APP_REDRAW_NONE;
        if(s_page==SETTINGS_QUOTE_FONT)return APP_REDRAW_PAGE;
        s_content_present_pending = true;
        return APP_REDRAW_AREA;
    }
    if (ev->type != UI_GESTURE_TAP) return APP_REDRAW_NONE;

    if (s_page == SETTINGS_TIME_EDIT) {
        if (settings_close_hit(ev)) { s_page = SETTINGS_TIME; return APP_REDRAW_PAGE; }
        if (ev->y0 >= UI_PAGE_Y(354) && ev->y0 < UI_PAGE_Y(597)) {
            int field = (ev->x0 - 36) / 122;
            if (ev->x0 >= 36 && field >= 0 && field < 5 && (ev->x0 - 36) % 122 < 106) {
                if (ev->y0 < UI_PAGE_Y(416)) time_adjust(field, 1);
                else if (ev->y0 >= UI_PAGE_Y(535)) time_adjust(field, -1);
                else return APP_REDRAW_NONE;
                s_notice[0] = 0;
                return APP_REDRAW_PAGE;
            }
        }
        if (ev->y0 >= UI_PAGE_Y(767) && ev->y0 < UI_PAGE_Y(845)) { (void)time_save(); return APP_REDRAW_PAGE; }
        if (ev->y0 >= UI_PAGE_Y(874) && ev->y0 < UI_PAGE_Y(952)) { s_page = SETTINGS_TIME; return APP_REDRAW_PAGE; }
        return APP_REDRAW_NONE;
    }
    int tab = ui_nav_hit(ev->x0, ev->y0);
    if (tab >= 0) { ui_nav_request(ctx, tab); return APP_REDRAW_NONE; }
    if (s_page == SETTINGS_MAIN) return settings_main_tap(ctx, ev);
    if (time_zone_page()) return time_zone_tap(ctx, ev);
    int y = ev->y0;

    if (s_page == SETTINGS_WALLPAPER && y < UI_PAGE_Y(190)) {
        if(settings_close_hit(ev)){s_page=SETTINGS_MAIN;return APP_REDRAW_PAGE;}
        return APP_REDRAW_NONE;
    }


    if(s_page==SETTINGS_WALLPAPER){
        if(y>=UI_PAGE_Y(236)&&y<UI_PAGE_Y(406)){wallpaper_picker_open(ctx,WALLPAPER_PICK_FIXED);return APP_REDRAW_PAGE;}
        if(y>=UI_PAGE_Y(426)&&y<UI_PAGE_Y(596)){wallpaper_picker_open(ctx,WALLPAPER_PICK_ROTATION);return APP_REDRAW_PAGE;}
        if(y>=UI_PAGE_Y(616)&&y<UI_PAGE_Y(786)){wallpaper_picker_open(ctx,WALLPAPER_PICK_READING_COVER);return APP_REDRAW_PAGE;}
        return APP_REDRAW_NONE;
    }

    if(s_page==SETTINGS_IDLE_SLEEP&&settings_close_hit(ev)){s_page=SETTINGS_POWER_SLEEP;return APP_REDRAW_PAGE;}
    if (s_page != SETTINGS_MAIN && settings_close_hit(ev)) {
        if (s_page == SETTINGS_CONFIG && s_config_confirm) {
            s_config_confirm=false;
            s_notice[0]=0;
        } else s_page = s_page == SETTINGS_FIRMWARE_SUPPORT ? SETTINGS_FIRMWARE_INFO : SETTINGS_MAIN;
        return APP_REDRAW_PAGE;
    }
    if (s_page != SETTINGS_MAIN && y < UI_PAGE_Y(190)) return APP_REDRAW_NONE;
    if (s_page == SETTINGS_FIRMWARE_INFO) {
        if (settings_tapped(firmware_update_rect(0),ev)) {
            s_page=SETTINGS_ONLINE_UPDATE;s_online_pending=true;s_online_confirm=false;
            s_online_stats_save_failed=false;
            s_online_seen=0;s_online_drawn_valid=s_online_progress_only=false;s_online_drawn_at=s_online_reboot_at=0;
            return APP_REDRAW_PAGE;
        }
        if (settings_tapped(firmware_update_rect(1),ev)) {
            s_notice[0] = 0; upgrade_open(); return APP_REDRAW_PAGE;
        }
        if (settings_tapped(firmware_support_rect(),ev)) {
            s_page = SETTINGS_FIRMWARE_SUPPORT;
            return APP_REDRAW_PAGE;
        }
        return APP_REDRAW_NONE;
    }
    if (s_page == SETTINGS_BATTERY) {
        if (y>=UI_PAGE_Y(346) && y<UI_PAGE_Y(414) && ev->x0>=36 && ev->x0<648) {
            s_battery_week = ev->x0>=348; return APP_REDRAW_PAGE;
        }
        return APP_REDRAW_NONE;
    }
    if (s_page == SETTINGS_WIFI) {
        if (y >= UI_PAGE_Y(408) && y < UI_PAGE_Y(408)+SETTINGS_ROW_H) {
            extern const app_desc_t app_transfer;
            app_transfer_request_wifi_setup();
            ctx->request_app = &app_transfer;
        }
        return APP_REDRAW_NONE;
    }
    if (font_picker_page()) {
        if (s_page == SETTINGS_SYSTEM_FONT) {
            EpdRect install = standard_font_entry_rect();
            if (s_standard_font_entry && ui_rect_hit(install,ev->x0,ev->y0) && ui_rect_hit(install,ev->x,ev->y)) {
                ttf_name_preview_pause();
                ui_standard_font_open(STANDARD_FONT_SETTINGS);
                return APP_REDRAW_PAGE;
            }
            for (int i = 0; i < 4; ++i) if ((ev->x0-(system_size_rect(i).x+50))*(ev->x0-(system_size_rect(i).x+50))+(y-UI_PAGE_Y(300))*(y-UI_PAGE_Y(300))<=2500) {
                if(app_settings_set_system_font_size(size_values[i])!=ESP_OK){ui_nav_notice_show(UI_MSG("保存失败，请重试"),ctx->now_ms);return APP_REDRAW_PAGE;}
                ttf_name_preview_pause();
                s_font_page=0;
                ui_text_set_system_scale(true);
                return APP_REDRAW_PAGE;
            }
        }
        for(int direction=-1;direction<=1;direction+=2){
            EpdRect target = s_page==SETTINGS_SYSTEM_FONT ? ui_nav_page_arrow_rect(direction,SYSTEM_FONT_PAGER_Y) :
                                                           ui_nav_pager_rect(direction);
            if(ui_rect_hit(target,ev->x0,y)&&ui_rect_hit(target,ev->x,ev->y))
                return font_list_turn(direction)?APP_REDRAW_PAGE:APP_REDRAW_NONE;
        }
        int top = font_list_top(), rows = font_list_rows();
        if (y < top || y >= top + rows*font_list_step() || (y-top)%font_list_step() >= font_list_step()-12 || ev->x0 < 36 || ev->x0 >= 648) return APP_REDRAW_NONE;
        int index = s_font_page * rows + (y - top) / font_list_step();
        if (index >= font_list_count()) return APP_REDRAW_NONE;
        const ttf_font_item_t *item = font_list_item(index);
        if(s_page==SETTINGS_QUOTE_FONT){
            ttf_name_preview_pause();
            content_banner_config_t next=s_banner_draft;
            const char *path=item&&strcmp(item->path,s_quote_system_font.path)?item->path:"";
            strlcpy(next.font,path,sizeof(next.font));
            if(!banner_preview_apply(&next,true))return APP_REDRAW_PAGE;
            s_page=SETTINGS_HOME_QUOTE;return APP_REDRAW_PAGE;
        }
        ttf_name_preview_pause();
        if(app_font_save_choice(APP_FONT_SYSTEM,ui_i18n_english(),item?item->path:"")!=ESP_OK){ui_nav_notice_show(UI_MSG("保存失败，请重试"),ctx->now_ms);return APP_REDRAW_PAGE;}
        app_font_activate_system();
        s_font_page=index/font_list_rows();
        return APP_REDRAW_PAGE;
    }

    if (s_page == SETTINGS_TIME) {
        if (settings_tapped(time_zone_row, ev)) {
            s_page = SETTINGS_TIME_ZONE;
            return APP_REDRAW_PAGE;
        }
        if (settings_tapped(time_action_rect(TIME_SYNC), ev)) {
            if (s_sync_pending || s_sync_active) return APP_REDRAW_NONE;
            s_sync_pending = true;
            ui_snprintf(s_notice, sizeof(s_notice), UI_MSG("正在获取网络时间…"));
            return APP_REDRAW_PAGE;
        }
        if (settings_tapped(time_action_rect(TIME_MANUAL), ev)) {
            time_open();
            return APP_REDRAW_PAGE;
        }
        int chip_width;
        (void)status_date_chip_size(&chip_width);
        for (unsigned i = 0; i < STATUS_DATE_OPTIONS; ++i) {
            if (!settings_tapped(status_date_chip_rect(i, chip_width), ev)) continue;
            if (status_date_options[i].choice == app_settings_status_date()) return APP_REDRAW_NONE;
            (void)app_settings_set_status_date(status_date_options[i].choice);
            return APP_REDRAW_PAGE;
        }
        return APP_REDRAW_NONE;
    }
    if(s_page==SETTINGS_CLOUD){
        int content_y=y+s_cloud_scroll;
        for (int i = 0; i < 3; ++i) {
            if (content_y < cloud_row_y(i) || content_y >= cloud_row_y(i) + SETTINGS_ROW_H) continue;
            if (i == 2) return nutstore_folder_picker_open();
            cloud_editor_open(i + 2);
            break;
        }
        return APP_REDRAW_PAGE;
    }
    if(s_page==SETTINGS_IDLE_SLEEP){
        for(int i=0;i<6;++i)if(ui_rect_hit(idle_sleep_rect(i),ev->x0,y)){
            esp_err_t saved=app_settings_set_idle_sleep_minutes(idle_sleep_minutes[i]);
            if(saved==ESP_OK)s_page=SETTINGS_POWER_SLEEP;
            else{(void)app_settings_take_save_error();ui_snprintf(s_notice,sizeof(s_notice),UI_MSG("保存失败，请重试"));}
            return APP_REDRAW_PAGE;
        }
        return APP_REDRAW_NONE;
    }
    if (s_page == SETTINGS_POWER_SLEEP) {
        if (y >= UI_PAGE_Y(300) && y < UI_PAGE_Y(432)) {
            if(app_settings_set_staged_shutdown(false)!=ESP_OK){(void)app_settings_take_save_error();ui_snprintf(s_notice,sizeof(s_notice),UI_MSG("保存失败，请重试"));}
            return APP_REDRAW_PAGE;
        }
        if (y >= UI_PAGE_Y(454) && y < UI_PAGE_Y(586)) {
            if(app_settings_set_staged_shutdown(true)!=ESP_OK){(void)app_settings_take_save_error();ui_snprintf(s_notice,sizeof(s_notice),UI_MSG("保存失败，请重试"));}
            return APP_REDRAW_PAGE;
        }
        if(y>=UI_PAGE_Y(714)&&y<UI_PAGE_Y(714)+SETTINGS_ROW_H){s_page=SETTINGS_IDLE_SLEEP;return APP_REDRAW_PAGE;}
        return APP_REDRAW_NONE;
    }
    if (s_page == SETTINGS_CONFIG) {
        if (settings_tapped(settings_config_button(CONFIG_RESET), ev)) {
            s_config_confirm = false;
            s_reset_confirm = true;
            s_notice[0] = 0;
            return APP_REDRAW_PAGE;
        }
        if (settings_tapped(settings_config_button(CONFIG_SAVE), ev)) {
            s_config_confirm = false;
            s_config_feedback = CONFIG_SAVE;
            esp_err_t err = app_settings_backup_save();
            ui_snprintf(s_notice, sizeof(s_notice), "%s",
                     err == ESP_OK ? UI_MSG("已保存到 TF 卡根目录") :
                     err == ESP_ERR_INVALID_STATE ? UI_MSG("请检查TF卡、结束同步或先重试恢复") :
                     UI_MSG("保存失败，请检查 TF 卡剩余空间"));
            return APP_REDRAW_PAGE;
        }
        if (settings_tapped(settings_config_button(CONFIG_RESTORE), ev)) {
            s_config_feedback = CONFIG_RESTORE;
            if (!s_config_confirm) {
                s_config_confirm = true;
                ui_snprintf(s_notice, sizeof(s_notice), UI_MSG("恢复将覆盖当前设置，请再点按一次确认"));
                return APP_REDRAW_PAGE;
            }
            s_config_confirm = false;
            esp_err_t err = app_settings_backup_restore();
            if (err == ESP_OK) {
                // 先让恢复的字体偏好和阅读记录失效，再重新装载。/ Refresh font choices and reading records before reloading.
                book_store_notify_changed();
                ttf_font_scan();
                app_font_activate_system();
                ui_text_set_system_scale(true);
            }
            char saved_ssid[33] = {0};
            bool wifi_saved = false;
            if (err == ESP_OK)
                (void)read_pico_transfer_get_saved_wifi(saved_ssid, &wifi_saved);
            ui_snprintf(s_notice, sizeof(s_notice), "%s",
                     err == ESP_OK ? (wifi_saved ? UI_MSG("配置已恢复，WiFi 请重新连接") :
                                                   UI_MSG("配置已恢复")) :
                     err == ESP_ERR_INVALID_STATE ? UI_MSG("请检查TF卡，并先结束坚果云同步") :
                     err == ESP_ERR_NOT_FOUND ? UI_MSG("未找到 Pico-settings.backup") :
                     err == ESP_ERR_INVALID_RESPONSE ? UI_MSG("配置文件损坏或版本不兼容") :
                     UI_MSG("恢复未完成，请重试"));
            return APP_REDRAW_PAGE;
        }
        return APP_REDRAW_NONE;
    }

    return APP_REDRAW_NONE;
}
static app_redraw_t on_key(app_ctx_t *ctx, int key) {
#ifdef IFINK_BLE_PAGER
    if (s_page == SETTINGS_BLE_PAGER) {
        if (key != UI_KEY_2) return ble_pager_turn(key == UI_KEY_1 ? -1 : 1);
        read_pico_ble_pager_learn_key(0);
        s_page = SETTINGS_MAIN;
        return APP_REDRAW_PAGE;
    }
#endif
    if (cloud_settings_page())
        return key == UI_KEY_2 ? cloud_settings_back() : cloud_settings_turn(key == UI_KEY_1 ? -1 : 1);
    if (s_page == SETTINGS_INPUT) {
        if (key != UI_KEY_2) return APP_REDRAW_NONE;
        app_redraw_t redraw = ui_standard_font_back();
        if (!ui_standard_font_visible(STANDARD_INPUT_SETTINGS)) s_page = SETTINGS_MAIN;
        return redraw;
    }
    if (s_page == SETTINGS_DICTIONARY) {
        if (key != UI_KEY_2) return ui_dictionary_catalog_turn(key == UI_KEY_1 ? -1 : 1);
        app_redraw_t redraw = ui_dictionary_catalog_back();
        if (!ui_dictionary_catalog_visible()) s_page = SETTINGS_MAIN;
        return redraw;
    }
    if (ui_standard_font_visible(STANDARD_FONT_SETTINGS))
        return key==UI_KEY_2?ui_standard_font_back():APP_REDRAW_NONE;
    if (settings_exit_blocked()) return APP_REDRAW_NONE;
    if (wallpaper_picker_page()) return wallpaper_picker_result(app_files_wallpaper_key(ctx,key));
    if (key != UI_KEY_2) {
        int direction = key == UI_KEY_1 ? -1 : 1;
        if (s_page == SETTINGS_MAIN) return settings_list_turn(direction);
        if (s_page == SETTINGS_TIME_ZONE_CITY) return time_zone_turn(direction);
        if (s_page == SETTINGS_CLOUD) {
            int limit = cloud_scroll_limit();
            int next = s_cloud_scroll + direction * (UI_NAV_TOP - UI_PAGE_Y(190) - SETTINGS_ROW_H);
            if (next > limit) next = limit;
            if (next < 0) next = 0;
            if (next == s_cloud_scroll) return APP_REDRAW_NONE;
            s_cloud_scroll = next;
            s_content_present_pending = true;
            return APP_REDRAW_AREA;
        }
        if(font_picker_page())return font_list_turn(direction)?APP_REDRAW_PAGE:APP_REDRAW_NONE;
        if (banner_picker_page()) {
            EpdRect target = ui_nav_pager_rect(direction);
            ui_gesture_event_t tap = ui_tap_at(target.x + target.width / 2, target.y + target.height / 2);
            return banner_picker_gesture(ctx,&tap);
        }
        return APP_REDRAW_NONE;
    }
    if (s_page == SETTINGS_TEXT_EDIT) return cancel_profile_editor();
    if (s_page == SETTINGS_HOME_QUOTE) return banner_editor_cancel(ctx);
    if (s_page == SETTINGS_MAIN) {
        ui_nav_request(ctx,0);
        return APP_REDRAW_NONE;
    }
    EpdRect target = ui_nav_subpage_close_rect();
    ui_gesture_event_t tap = ui_tap_at(target.x + target.width / 2, target.y + target.height / 2);
    return on_gesture(ctx,&tap);
}

static app_redraw_t on_key_long(app_ctx_t *ctx, int key) {
    if (key == UI_KEY_2 && s_page == SETTINGS_INPUT &&
        (input_dictionary_status().busy || ui_input_dictionary_wifi_pending()))
        return on_key(ctx,key);
    if (key == UI_KEY_2 && s_page == SETTINGS_DICTIONARY &&
        (standard_font_status().busy || ui_dictionary_catalog_wifi_pending()))
        return on_key(ctx,key);
    if (key == UI_KEY_2 && ui_standard_font_visible(STANDARD_FONT_SETTINGS)) return ui_standard_font_back();
    if (key == UI_KEY_2 && !settings_exit_blocked()) ui_nav_request(ctx,0);
    return APP_REDRAW_NONE;
}
static void settings_exit(app_ctx_t *ctx) {
    if (s_sync_pending || s_sync_active) app_time_service_stop();
    s_sync_pending = s_sync_active = false;
    if (cloud_settings_page()) cloud_leave();
    s_reset_confirm = false;
    ui_standard_font_leave(STANDARD_FONT_SETTINGS);
    ui_standard_font_leave(STANDARD_INPUT_SETTINGS);
    ui_dictionary_catalog_leave();
    ttf_name_preview_pause();
    (void)ctx;app_files_wallpaper_close();banner_picker_clear();online_close();quote_preview_clear();s_quote_dragging=false;s_banner_height_drag=0;ui_text_input_clear(&s_text_input);memset(s_editor,0,sizeof(s_editor));
}
static void on_before_lock(app_ctx_t *ctx) {
    if (s_sync_pending || s_sync_active) {
        app_time_service_stop();
        s_sync_pending = s_sync_active = false;
        s_notice[0] = 0;
    }
    if (cloud_settings_page()) cloud_close();
    s_reset_confirm = false;
    ui_standard_font_interrupt(STANDARD_FONT_SETTINGS);
    ui_standard_font_interrupt(STANDARD_INPUT_SETTINGS);
    ui_dictionary_catalog_interrupt();
    (void)ctx; online_close();s_quote_dragging=false;s_banner_height_drag=0;
    // 锁屏保留普通草稿；密码清除内容、光标及显示状态，唤醒后可重新输入。
    // Keep ordinary drafts across lock; wipe secret text, cursor and reveal state together.
    if (s_page == SETTINGS_TEXT_EDIT && s_text_input.secret) ui_text_input_clear(&s_text_input);
}
static bool no_menu_handle(app_ctx_t *ctx) { (void)ctx; return false; }
static bool settings_present(app_ctx_t *ctx, app_redraw_t redraw) {
    if(redraw==APP_REDRAW_AREA&&s_status_notice_only){
        EpdRect r={0,0,UI_LOCK_WIDTH,UI_STATUS_HEIGHT};epd_fill_rect(r,UI_GRAY_WHITE,ctx->fb);ui_nav_status(ctx->fb);
        guard_draw_result(ctx->hl,update_display_area_diff_with(ctx->hl,&E0470_WAVEFORM,MODE_GL16,r));s_status_notice_only=false;return true;
    }
    if(redraw==APP_REDRAW_PAGE||redraw==APP_REDRAW_FULL){
        s_status_notice_only=false;
        s_banner_thumb_area=(EpdRect){0};
        s_font_names_dirty=(EpdRect){0};
    }
    if(redraw==APP_REDRAW_AREA&&banner_picker_page()&&s_banner_thumb_area.width){
        EpdRect area=s_banner_thumb_area;
        s_banner_thumb_area=(EpdRect){0};
        guard_draw_result(ctx->hl,update_display_natural_area(ctx->hl,area));
        return true;
    }
    if ((redraw == APP_REDRAW_PAGE || redraw == APP_REDRAW_FULL) && !font_picker_page())
        ttf_name_preview_pause();
    if (redraw == APP_REDRAW_AREA && font_picker_page() && s_font_names_dirty.width) {
        EpdRect area = s_font_names_dirty;
        s_font_names_dirty = (EpdRect){0};
        guard_draw_result(ctx->hl,update_display_natural_area(ctx->hl,area));
        return true;
    }
    if (redraw == APP_REDRAW_AREA && s_page == SETTINGS_INPUT) {
        EpdRect area = ui_input_dictionary_draw_update(ctx->fb);
        guard_draw_result(ctx->hl,update_display_natural_area(ctx->hl,area));
        return true;
    }
    if (redraw == APP_REDRAW_AREA && s_page == SETTINGS_DICTIONARY) {
        EpdRect area = ui_dictionary_catalog_draw_update(ctx->fb);
        if (area.width > 0)
            guard_draw_result(ctx->hl,update_display_natural_area(ctx->hl,area));
        return true;
    }
    if(redraw==APP_REDRAW_AREA&&s_page==SETTINGS_ONLINE_UPDATE){
        if_update_status_t status;if_update_get_status(&status);
        bool progress_only=s_online_progress_only&&!online_stage_changed(&status);
        EpdRect area=online_update_rect(progress_only);
        if(progress_only){online_progress_draw(ctx->fb,&status);online_remember(&status);}
        else render(ctx,ctx->fb);
        // 阶段变化及时显示；普通进度只更新条和数字，不触碰标题、提示或底栏。
        // Show stage changes promptly; ordinary progress updates only the bar/count, leaving header, hints and footer untouched.
        guard_draw_result(ctx->hl,update_display_natural_area(ctx->hl,area));
        s_online_progress_only=false;
        return true;
    }
    if(redraw==APP_REDRAW_AREA&&s_page==SETTINGS_HOME_QUOTE){
        render(ctx,ctx->fb);
        guard_draw_result(ctx->hl,update_display_area_diff_with(ctx->hl,&E0470_WAVEFORM,MODE_GL16,banner_height_rect(s_banner_height_row)));
        return true;
    }
    if(redraw==APP_REDRAW_AREA&&s_page==SETTINGS_QUOTE_FONT){
        EpdRect area={0,190,UI_LOCK_WIDTH,140};
        epd_fill_rect(area,UI_GRAY_WHITE,ctx->fb);
        quote_font_size_draw(ctx->fb);
        guard_draw_result(ctx->hl,update_display_area_diff_with(ctx->hl,&E0470_WAVEFORM,MODE_GL16,area));
        return true;
    }
    if(redraw==APP_REDRAW_AREA && s_page==SETTINGS_TEXT_EDIT){
        render(ctx,ctx->fb);
        guard_draw_result(ctx->hl,update_display_area_diff_with(ctx->hl,&E0470_WAVEFORM,MODE_GL16,ui_text_input_area()));
        return true;
    }
    if (redraw == APP_REDRAW_AREA && s_content_present_pending &&
        (s_page == SETTINGS_MAIN ||
         s_page == SETTINGS_CLOUD || s_page == SETTINGS_SYSTEM_FONT)) {
        s_content_present_pending = false;
        render(ctx, ctx->fb);
        int top = s_page == SETTINGS_MAIN ? UI_SUBPAGE_RULE_Y + UI_SECTION_LINE_HEIGHT : UI_PAGE_Y(190);
        EpdRect area = {0, top, UI_LOCK_WIDTH, UI_NAV_TOP - top};
        // 切换分组、翻页及滚动只驱动正文内变化的像素。
        // Group switches, paging and scrolling drive only changed pixels in the content area.
        guard_draw_result(ctx->hl, update_display_natural_area(ctx->hl, area));
        return true;
    }
    if(redraw==APP_REDRAW_PAGE){render(ctx,ctx->fb);
        SHELF_PERF_SCOPE(nav_output_perf,SP_NAV_OUTPUT,3,redraw);
        guard_draw_result(ctx->hl,
        s_page==SETTINGS_MAIN?update_display_root_page(ctx->hl,(EpdRect){0},ui_nav_rect()):
        update_display_natural_page(ctx->hl,(EpdRect){0}));return true;}
    return false;
}

static void settings_media_lost(app_ctx_t *ctx){
    if (s_page == SETTINGS_NUTSTORE_FOLDERS) cloud_close();
    ui_standard_font_media_changed(STANDARD_FONT_SETTINGS,false);
    ui_standard_font_media_changed(STANDARD_INPUT_SETTINGS,false);
    ui_dictionary_catalog_interrupt();
    ui_dictionary_catalog_media_changed();
    if (s_page==SETTINGS_SYSTEM_FONT) { s_standard_font_entry=true; s_font_page=0; }
    if(wallpaper_picker_page())app_files_wallpaper_media_changed(ctx,false);
    if(banner_picker_page()){banner_picker_clear();s_banner_image_total=0;}
    if(s_page==SETTINGS_QUOTE_FONT){s_quote_font_catalog_count=0;quote_font_select_page("");}
}
static void settings_media_ready(app_ctx_t *ctx){
    ui_standard_font_media_changed(STANDARD_FONT_SETTINGS,true);
    ui_standard_font_media_changed(STANDARD_INPUT_SETTINGS,true);
    ui_dictionary_catalog_media_changed();
    if (s_page==SETTINGS_SYSTEM_FONT) system_font_picker_open();
    if(wallpaper_picker_page())app_files_wallpaper_media_changed(ctx,true);
    if(banner_picker_page())banner_picker_open();
    if(s_page==SETTINGS_QUOTE_FONT)quote_font_picker_open();
}
static bool settings_prevent_idle_sleep(app_ctx_t *ctx){
    (void)ctx;if_update_status_t status;if_update_get_status(&status);
    cloud_status_t onedrive = {0};
    if (cloud_settings_page()) cloud_get_status(&onedrive);
    return onedrive.busy||status.busy||s_local_pending||s_upgrade_restart||standard_font_status().busy;
}
const app_desc_t app_device_settings = {
    .title = UI_MSG("设置 Settings"), .detail = UI_MSG("显示、连接与设备"), .enter_full = false,
    .owns_keys = true, .menu_handle_enabled = no_menu_handle,
    .prevent_idle_sleep=settings_prevent_idle_sleep,
    .on_media_lost=settings_media_lost,.on_media_ready=settings_media_ready,
    .on_enter = on_enter, .on_exit = settings_exit, .on_before_lock = on_before_lock, .render = render, .on_tick = on_tick, .on_gesture = on_gesture, .on_key = on_key,
    .on_key_long = on_key_long, .defer_middle_short = true,
    .present = settings_present,
};
