/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 * 自定义固件修改：文件页支持 Markdown 打开和关联附件清理。
 * Modified derivative: Markdown open/cleanup; remove root title and move BOOT to Settings.
 * 自定义固件修改：根页内容上移，升级入口迁移至设置。
 *
 * 中文：应用入口、TF 卡目录浏览及 USB/Wi-Fi 传输。
 * English: Applications hub, SD directory browser and USB/Wi-Fi transfer routes.
 */
#include <dirent.h>
#include <stdarg.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include "app.h"
#include "shelf_perf.h"
#include "app_config.h"
#include "app_content_open.h"
#include "app_transfer_mode.h"
#include "book_epub.h"
#include "book_excerpts.h"
#include "book_store.h"
#include "book_index_cache.h"
#include "book_progress.h"
#include "content_library.h"
#include "document_store.h"
#include "offline_dictionary.h"
#include "record_store_media.h"
#include "book_title.h"
#include "display.h"
#include "e0470_epaper_waveform.h"
#include "file_tree.h"
#include "file_references.h"
#include "file_thumbnail.h"
#include "file_thumbnail_ui.h"
#include "../assets/file_app_icons.h"
#include "../assets/reading_excerpts_app_icon.h"
#include "book_cover.h"
#include "read_pico_sd.h"
#include "read_pico_search.h"
#include "settings.h"
#include "settings_storage.h"
#include "ttf_font.h"
#include "app_font_context.h"
#include "standard_font_install.h"
#include "../font/font_path_policy.h"
#include "ui_gesture.h"
#include "ui_kit.h"
#include "ui_text_input.h"
#include "ui_nav.h"
#include "ui_wallpaper.h"
#include "ui_bitmap.h"
#include "app_wallpaper_picker.h"
#include "ui_menu.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "esp_attr.h"
#include "esp_timer.h"
#ifndef PICO_HOST_SIMULATOR
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#endif

#define FILE_MAX 96
typedef struct { char path[288]; char name[128]; off_t size; bool is_dir; } file_item_t;
// 文件列表放 PSRAM：内部 RAM 已被静态占用到约 90%，而 BLE 控制器只能用内部 RAM，
// 列表这类大数组没必要跟它抢。
// The file list lives in PSRAM. Internal RAM is already around 90% statically used and the BLE
// controller can only use internal RAM, so a list this big has no business holding any of it.
static file_item_t *s_files;

static bool files_alloc(void) {
    if (!s_files)
        s_files = heap_caps_calloc(FILE_MAX, sizeof(file_item_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return s_files != NULL;
}
static int s_count, s_folder, s_page, s_apps_page;
static int s_requested_folder = -1;
static bool s_scan_pending;
static char s_message[192];
static int64_t s_now_ms;
static unsigned s_notice_serial;
static bool s_wallpaper_eligible;
static EpdRect s_status_area;
static int64_t file_now_ms(void){
#ifdef PICO_HOST_SIMULATOR
    return s_now_ms;
#else
    return esp_timer_get_time()/1000;
#endif
}
static void file_notice(const char *format,...){
    char text[384];va_list args;va_start(args,format);
    vsnprintf(text,sizeof(text),ui_message(format),args);va_end(args);
    ui_snprintf(s_message,sizeof(s_message),"%s",text);
    ui_nav_notice_show(s_message,file_now_ms());++s_notice_serial;
}
static char s_dir[288] = "/sdcard";
static read_pico_sd_info_t s_sd;
typedef enum { FILE_VIEW_LIST, FILE_VIEW_ACTIONS, FILE_VIEW_RENAME, FILE_VIEW_MOVE,
               FILE_VIEW_WALLPAPER_PREVIEW, FILE_VIEW_FONT_PREVIEW, FILE_VIEW_BATCH,
               FILE_VIEW_OVERVIEW } file_view_t;
static file_view_t s_view;
static char s_storage_entry[sizeof(s_dir)];
static bool s_picker,s_picker_rotation,s_picker_done,s_picker_grid,s_picker_preview_ok,s_picker_eligible;
static bool s_picker_reading_cover;
static uint8_t *s_picker_preview;
static bool picker_current(const file_item_t *item);
static bool supported(int folder,const char *name);
static void picker_header(uint8_t *fb);
static void picker_button(uint8_t *fb,const char *label,bool enabled);
static void picker_render_preview(uint8_t *fb);
static EpdRect file_pager_rect(int direction);

static file_item_t s_selected;
static file_item_t *s_batch_items;
static unsigned s_batch_count;
static bool s_batch_move, s_batch_delete;
typedef enum { FILE_CONFIRM_NONE, FILE_CONFIRM_DELETE, FILE_CONFIRM_MOVE } file_confirm_t;
static file_confirm_t s_confirm;
static bool s_confirm_font;
static int s_font_preview_px;
static uint8_t s_font_preview_coverage;
static int s_move_origin_folder, s_move_origin_page;
static char s_move_origin_dir[288];
static char s_editor[121], s_editor_ext[16], s_editor_notice[96];
static ui_text_input_t s_text_input;
static void scan_folder(int folder);
static void rescan_current(void);
static void storage_files_changed(const char *from, const char *to);
// 仅图片查看返回时恢复浏览位置，普通进入应用仍从根界面开始。
// Restore browser context only on an image return, not on a normal Apps entry.
static struct {bool valid;int folder,page;char dir[288];} s_image_origin;
static bool s_image_restore;
static int s_image_restore_page=-1;
void app_files_request_image_return(void){s_image_restore=s_image_origin.valid;}


static const char *const names[] = {UI_MSG("书籍"), UI_MSG("图片"), UI_MSG("字体"), UI_MSG("存储卡管理")};
static const char *folder_root(int folder) {
    if (folder == 0) return app_settings_books_dir();
    if (folder == 1) return "/sdcard/pictures";
    if (folder == 2) return app_settings_fonts_dir();
    return s_dir;
}
typedef enum { BATCH_NONE, BATCH_BOOKS, BATCH_DOCUMENTS } batch_kind_t;
static batch_kind_t batch_kind(void){
    if(s_picker||s_folder<0||s_view==FILE_VIEW_MOVE)return BATCH_NONE;
    const char *root=app_settings_books_dir(),*path=folder_root(s_folder);
    size_t len=strlen(root);
    if(!strncasecmp(path,root,len)&&(!path[len]||path[len]=='/'))return BATCH_BOOKS;
    return document_store_local_directory(path)?BATCH_DOCUMENTS:BATCH_NONE;
}
static bool batch_eligible(const file_item_t *item,batch_kind_t kind){
    if(item->is_dir)return false;
    if(kind==BATCH_DOCUMENTS)return document_store_local_path(item->path);
    if(kind!=BATCH_BOOKS)return false;
    const char *ext=strrchr(item->name,'.');
    return ext&&(!strcasecmp(ext,".txt")||!strcasecmp(ext,".epub"));
}
static int batch_index(const char *path){
    for(unsigned i=0;i<s_batch_count;++i)if(!strcmp(s_batch_items[i].path,path))return (int)i;
    return -1;
}
static void batch_remove(unsigned index){
    --s_batch_count;
    memmove(&s_batch_items[index],&s_batch_items[index+1],(s_batch_count-index)*sizeof(*s_batch_items));
}
static void batch_reset(void){
    free(s_batch_items);s_batch_items=NULL;s_batch_count=0;
    s_batch_move=s_batch_delete=false;
}
static void batch_toggle(const file_item_t *item){
    int index=batch_index(item->path);
    if(index>=0){batch_remove((unsigned)index);return;}
    if(!s_batch_items)s_batch_items=heap_caps_malloc(FILE_MAX*sizeof(*s_batch_items),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    if(!s_batch_items){file_notice(UI_MSG("内存不足"));return;}
    if(s_batch_count<FILE_MAX)s_batch_items[s_batch_count++]=*item;
}
static bool s_grid_modes[2];
typedef struct { uint8_t *pixels; unsigned width,height; bool image_folder; } file_thumb_t;
static file_thumb_t s_thumbs[9];
static int s_thumb_page=-1;
static char s_thumb_dir[288];
// 使用路径段边界，不能把pictures-old误判为图片目录。/ Match path segments, never pictures-old.
static int image_tree(const char *path) {
    static const char *const roots[]={PICO_BANNER_PATH,PICO_BANNER_LEGACY_PATH,PICO_PICTURES_PATH};
    for(int i=0;i<3;++i){size_t n=strlen(roots[i]);if(!strncasecmp(path,roots[i],n)&&(!path[n]||path[n]=='/'))return i<2?1:0;}
    return -1;
}
static bool grid_available(void){return s_folder>=0&&s_view==FILE_VIEW_LIST&&(s_picker||image_tree(folder_root(s_folder))>=0);}
static bool grid_active(void){int tree=s_folder>=0?image_tree(folder_root(s_folder)):-1;return grid_available()&&(s_picker?s_picker_grid:s_grid_modes[tree]);}
static int grid_columns(void){return !s_picker&&image_tree(folder_root(s_folder))==1?2:3;}
static int grid_rows(void){return !s_picker&&image_tree(folder_root(s_folder))==1?4:3;}
static int file_row_height(void) { return ui_list_row_height(true); }
static bool picker_has_footer_action(void){return s_picker&&(!s_picker_reading_cover||s_picker_rotation);}
static bool picker_rotation_selectable(void) {
    return s_picker_reading_cover ? reading_cover_directory_valid(s_dir) : wallpaper_rotation_selectable(s_dir);
}
static int file_pager_top(void){return UI_NAV_PAGER_TOP-(picker_has_footer_action()?90:0);}
static int visible_rows(void) { return grid_active()?grid_columns()*grid_rows():ui_list_visible_rows(UI_PAGE_Y(214),s_view==FILE_VIEW_MOVE?865:file_pager_top(),file_row_height()); }
static EpdRect grid_toggle_rect(void){return(EpdRect){576,UI_PAGE_Y(75),72,64};}
static EpdRect grid_cell(int index){int cols=grid_columns(),height=(file_pager_top()-UI_PAGE_Y(214)-12)/grid_rows();return(EpdRect){36+(index%cols)*(612/cols),UI_PAGE_Y(214)+(index/cols)*height,612/cols,height};}
static void clear_thumbnails(void){for(unsigned i=0;i<9;++i){free(s_thumbs[i].pixels);s_thumbs[i]=(file_thumb_t){0};}s_thumb_page=-1;s_thumb_dir[0]=0;}
// 只在准备可见格子时验证子树，绘制时使用缓存；空目录和坏图片不冒充图片文件夹。
// Probe visible folder subtrees before rendering; empty/corrupt-only folders keep the plain icon.
static bool folder_image_accept(const char *path,void *context){
    (void)context;return ui_wallpaper_probe_image(path,s_picker);
}
static bool folder_has_images(const char *path){
    if (s_picker && s_picker_reading_cover) return ui_reading_cover_check_subtree(path) == WALLPAPER_ROTATION_OK;
    char selected[288];return wallpaper_rotation_pick(path,NULL,0,folder_image_accept,NULL,selected,sizeof(selected));
}
static void prepare_thumbnails(void){
    if(s_view!=FILE_VIEW_LIST)return;
    if(!grid_active()){clear_thumbnails();return;}
    const char *dir=folder_root(s_folder);
    if(s_thumb_page==s_page&&!strcmp(s_thumb_dir,dir))return;
    clear_thumbnails();s_thumb_page=s_page;snprintf(s_thumb_dir,sizeof(s_thumb_dir),"%s",dir);
    for(int row=0;row<visible_rows();++row){int index=s_page*visible_rows()+row;if(index>=s_count)break;
        if(s_files[index].is_dir){s_thumbs[row].image_folder=folder_has_images(s_files[index].path);continue;}
        const char *ext=strrchr(s_files[index].name,'.');if(!ext||(strcasecmp(ext,".jpg")&&strcasecmp(ext,".jpeg")&&strcasecmp(ext,".png")))continue;
        file_thumb_t *thumb=&s_thumbs[row];thumb->pixels=heap_caps_malloc(FILE_THUMB_BYTES,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
        if(thumb->pixels&&!file_thumbnail_load(s_files[index].path,thumb->pixels,&thumb->width,&thumb->height)){free(thumb->pixels);*thumb=(file_thumb_t){0};}
#ifndef PICO_HOST_SIMULATOR
        vTaskDelay(1);
#endif
    }
}
static const char *fixed_media_note(const char *path){
    if(!strcasecmp(path,"/sdcard/books"))return UI_MSG("书籍目录");
    if(!strcasecmp(path,"/sdcard/fonts"))return UI_MSG("字体目录");
    if(!strcasecmp(path,"/sdcard/markdown"))return UI_MSG("文档目录");
    if(!strcasecmp(path,PICO_PICTURES_PATH))return UI_MSG("图片目录");
    if(!strcasecmp(path,PICO_BANNER_PATH))return UI_MSG("横幅目录");
    if(!strcasecmp(path,PICO_WALLPAPER_PATH))return UI_MSG("壁纸目录");
    if(!strcasecmp(path,PICO_READING_COVERS_PATH))return UI_MSG("透明书封目录");
    return NULL;
}
static const char *root_note(const char *path){
    if(!strcasecmp(path,PICO_BANNER_LEGACY_PATH))return UI_MSG("旧版横幅");
    if(!strcasecmp(path,DICTIONARY_DIR))return UI_MSG("离线词典目录");
    if(!strcasecmp(path,BOOK_EXCERPTS_ROOT))return UI_MSG("阅读摘录目录");
    return fixed_media_note(path);
}
/* ---- 应用九宫格 / App grid ---- */

#ifdef IFINK_INKBUDDY
#include "app_inkbuddy.h"
#endif

// 保存后的编号不随构建选项变动，新应用追加到尾部。/ Keep stored IDs stable across build profiles and append new IDs.
typedef enum { APP_TILE_EMPTY, APP_TILE_STORAGE, APP_TILE_TRANSFER, APP_TILE_CLOUD, APP_TILE_BEADS,
               APP_TILE_DICTIONARY, APP_TILE_ONEDRIVE, APP_TILE_EXCERPTS, APP_TILE_TERMINAL, APP_TILE_ID_LIMIT,
} app_tile_t;

static const struct {
    app_tile_t app;
    const char *label;
} app_tiles[] = {
    {APP_TILE_STORAGE, UI_MSG("存储卡管理")},
    {APP_TILE_TRANSFER, UI_MSG("文件传输")},
    {APP_TILE_CLOUD, UI_MSG("坚果云同步")},
    {APP_TILE_BEADS, UI_MSG("数字拼豆")},
#ifdef IFINK_INKBUDDY
    {APP_TILE_TERMINAL, "终端模式"},
#endif
    {APP_TILE_DICTIONARY, UI_MSG("词典")},
    {APP_TILE_ONEDRIVE, "OneDrive"},
    {APP_TILE_EXCERPTS, UI_MSG("阅读摘录")},
};

enum {
    APPS_COLUMNS = 3, APPS_ROWS = 3, APPS_PER_PAGE = APPS_COLUMNS * APPS_ROWS,
    APPS_SLOT_COUNT = (APP_TILE_ID_LIMIT - 1) * APPS_PER_PAGE,
    APPS_GRID_TOP = UI_STATUS_HEIGHT + 24, APPS_PAGER_Y = UI_NAV_TOP - 44,
    APPS_GRID_HEIGHT = APPS_PAGER_Y - 72 - APPS_GRID_TOP,
};

static uint8_t s_apps_slots[APPS_SLOT_COUNT];
static int s_apps_edit_slot = -1;
static const char apps_layout_key[] = "app_tiles";

static const char *apps_label(app_tile_t app) {
    for (unsigned i = 0; i < sizeof(app_tiles) / sizeof(app_tiles[0]); ++i) {
        if (app_tiles[i].app != app) continue;
        if (app == APP_TILE_TERMINAL && ui_i18n_english()) return "Terminal";
        return app_tiles[i].label;
    }
    return NULL;
}

static int apps_on_page(const uint8_t *slots, int page) {
    int count = 0;
    for (int i = page * APPS_PER_PAGE; i < (page + 1) * APPS_PER_PAGE; ++i)
        count += slots[i] != APP_TILE_EMPTY;
    return count;
}

static void apps_compact_pages(uint8_t *slots) {
    int used = 0;
    for (int page = 0; page < APPS_SLOT_COUNT / APPS_PER_PAGE; ++page) {
        if (!apps_on_page(slots, page)) continue;
        if (page != used)
            memcpy(slots + used * APPS_PER_PAGE, slots + page * APPS_PER_PAGE, APPS_PER_PAGE);
        ++used;
    }
    memset(slots + used * APPS_PER_PAGE, 0, APPS_SLOT_COUNT - used * APPS_PER_PAGE);
}

static void apps_load_layout(void) {
    uint8_t stored[APPS_SLOT_COUNT];
    size_t size = sizeof(stored);
    nvs_handle_t handle;
    memset(s_apps_slots, 0, sizeof(s_apps_slots));
    if (nvs_open("read_pico", NVS_READONLY, &handle) == ESP_OK) {
        bool used[APP_TILE_ID_LIMIT] = {0};
        if (nvs_get_blob(handle, apps_layout_key, stored, &size) == ESP_OK && size <= sizeof(stored)) {
            for (size_t i = 0; i < size; ++i) {
                uint8_t id = stored[i];
                if (id >= APP_TILE_ID_LIMIT || used[id] || !apps_label(id)) continue;
                s_apps_slots[i] = id;
                used[id] = true;
            }
        }
        nvs_close(handle);
    }
    for (unsigned i = 0; i < sizeof(app_tiles) / sizeof(app_tiles[0]); ++i) {
        uint8_t id = app_tiles[i].app;
        if (memchr(s_apps_slots, id, sizeof(s_apps_slots))) continue;
        uint8_t *empty = memchr(s_apps_slots, APP_TILE_EMPTY, sizeof(s_apps_slots));
        if (empty) *empty = id;
    }
    apps_compact_pages(s_apps_slots);
}

static int apps_page_count(void) {
    for (int i = APPS_SLOT_COUNT - 1; i >= APPS_PER_PAGE; --i)
        if (s_apps_slots[i]) return i / APPS_PER_PAGE + 1;
    return 1;
}

static EpdRect apps_cell(int slot) {
    int col = slot % APPS_COLUMNS, row = slot / APPS_COLUMNS;
    int left = col * UI_LOCK_WIDTH / APPS_COLUMNS;
    int right = (col + 1) * UI_LOCK_WIDTH / APPS_COLUMNS;
    int top = row * APPS_GRID_HEIGHT / APPS_ROWS;
    int bottom = (row + 1) * APPS_GRID_HEIGHT / APPS_ROWS;
    return (EpdRect){left, APPS_GRID_TOP + top, right - left, bottom - top};
}

static void apps_draw_icon(uint8_t *fb, app_tile_t app, int x, int y) {
    const EpdRect file_icon = {x - FILE_APP_ICON_SIZE / 2, y - FILE_APP_ICON_SIZE / 2,
                               FILE_APP_ICON_SIZE, FILE_APP_ICON_SIZE};
    // 墨迹重心偏左，应用小图标向右作光学补偿。/ Shift left-heavy icon artwork right to optically center it.
    switch (app) {
    case APP_TILE_STORAGE:
        ui_bitmap_draw(fb, (EpdRect){file_icon.x + 2, file_icon.y, file_icon.width, file_icon.height}, storage_app_icon);
        break;
    case APP_TILE_TRANSFER:
        ui_bitmap_draw(fb, (EpdRect){file_icon.x + 5, file_icon.y, file_icon.width, file_icon.height}, transfer_app_icon);
        break;
    case APP_TILE_CLOUD:
        ui_draw_cloud_app_icon(fb, x, y, false);
        break;
    case APP_TILE_BEADS:
        ui_bitmap_draw(fb, file_icon, beads_app_icon);
        break;
    case APP_TILE_EXCERPTS:
        ui_bitmap_draw(fb, (EpdRect){file_icon.x + 6, file_icon.y, file_icon.width, file_icon.height},
                       reading_excerpts_app_icon);
        break;
    case APP_TILE_ONEDRIVE:
        ui_draw_cloud_app_icon(fb, x, y, true);
        break;
    case APP_TILE_DICTIONARY:
        ui_bitmap_draw(fb, (EpdRect){file_icon.x + 5, file_icon.y, file_icon.width, file_icon.height}, dictionary_app_icon);
        break;
    case APP_TILE_TERMINAL:
#ifdef IFINK_INKBUDDY
        ui_draw_icon(fb,x - 13,y,48,UI_ICON_CHEVRON_RIGHT,UI_GRAY_BLACK);
        epd_fill_rect((EpdRect){x + 7,y + 13,25,4},UI_GRAY_BLACK,fb);
#endif
        break;
    default:
        break;
    }
}

static void apps_storage_caption(const read_pico_sd_info_t *sd, char *caption, size_t capacity) {
    if (!sd->mounted) ui_snprintf(caption,capacity,UI_MSG("未挂载"));
    else if (!sd->space_valid || !sd->capacity_bytes) ui_snprintf(caption,capacity,UI_MSG("容量未知"));
    else {
        uint64_t used = sd->capacity_bytes > sd->free_bytes ? sd->capacity_bytes - sd->free_bytes : 0;
        ui_snprintf(caption,capacity,UI_MSG("已用 %.1f/%.1f GB"),used/1073741824.0,sd->capacity_bytes/1073741824.0);
    }
}

static void apps_draw(uint8_t *fb) {
    for (int col = 1; col < APPS_COLUMNS; ++col)
        epd_fill_rect((EpdRect){apps_cell(col).x,APPS_GRID_TOP,1,APPS_GRID_HEIGHT},UI_GRAY_ITEM_LINE,fb);
    for (int row = 0; row < APPS_ROWS; ++row)
        ui_hairline(fb,apps_cell(row * APPS_COLUMNS).y,0,UI_LOCK_WIDTH,UI_GRAY_ITEM_LINE);
    ui_hairline(fb,APPS_GRID_TOP + APPS_GRID_HEIGHT - 1,0,UI_LOCK_WIDTH,UI_GRAY_ITEM_LINE);

    int first = s_apps_page * APPS_PER_PAGE;
    for (int slot = 0; slot < APPS_PER_PAGE; ++slot) {
        app_tile_t app = s_apps_slots[first + slot];
        const char *label = apps_label(app);
        if (!label) continue;
        EpdRect cell = apps_cell(slot);
        int x = cell.x + cell.width / 2, y = cell.y + cell.height / 2;
        apps_draw_icon(fb,app,x,y - 32);
        int px = ui_text_fit_px(UI_TEXT_BODY,label,cell.width - 24,44);
        ui_text_fixed_vc(fb,x,y + 66,px,label,EPD_DRAW_ALIGN_CENTER,false);
        if (app == APP_TILE_STORAGE) {
            char usage[80];
            apps_storage_caption(&s_sd,usage,sizeof(usage));
            int caption = ui_text_fit_px(UI_TEXT_CAPTION,usage,cell.width - 24,30);
            ui_text_fixed_vc_gray(fb,x,y + 106,caption,usage,EPD_DRAW_ALIGN_CENTER,4,15);
        }
    }
    ui_nav_draw_page_arrows(fb,APPS_PAGER_Y,s_apps_page,apps_page_count(),ui_text_effective_px(UI_TEXT_CAPTION));
}

typedef enum { APPS_MOVE_PREVIOUS, APPS_MOVE_LEFT, APPS_MOVE_UP, APPS_MOVE_DOWN,
               APPS_MOVE_RIGHT, APPS_MOVE_NEXT, APPS_MOVE_COUNT } apps_move_t;

static int apps_move_target(int index, apps_move_t move) {
    if (index < 0 || index >= APPS_SLOT_COUNT || !s_apps_slots[index]) return -1;
    const int page = index / APPS_PER_PAGE, slot = index % APPS_PER_PAGE;
    switch (move) {
    case APPS_MOVE_LEFT: return slot % APPS_COLUMNS ? index - 1 : -1;
    case APPS_MOVE_UP: return slot >= APPS_COLUMNS ? index - APPS_COLUMNS : -1;
    case APPS_MOVE_DOWN: return slot < APPS_PER_PAGE - APPS_COLUMNS ? index + APPS_COLUMNS : -1;
    case APPS_MOVE_RIGHT: return slot % APPS_COLUMNS < APPS_COLUMNS - 1 ? index + 1 : -1;
    case APPS_MOVE_PREVIOUS:
    case APPS_MOVE_NEXT: {
        const int next = page + (move == APPS_MOVE_NEXT ? 1 : -1);
        if (next < 0 || next >= APPS_SLOT_COUNT / APPS_PER_PAGE) return -1;
        if (next == apps_page_count() && apps_on_page(s_apps_slots, page) < 2) return -1;
        const int start = next * APPS_PER_PAGE, match = start + slot;
        if (!s_apps_slots[match]) return match;
        for (int i = start; i < start + APPS_PER_PAGE; ++i)
            if (!s_apps_slots[i]) return i;
        return match;
    }
    default: return -1;
    }
}

static ui_action_card_t apps_move_card(void) {
    // 给最下一行应用名称留出阴影上方的空间。/ Keep the last row's app names above the shadow.
    const int top = UI_NAV_TOP - 178;
    return (ui_action_card_t){.top = top, .close = {592, top + 4, 76, 76}};
}

static EpdRect apps_move_button(apps_move_t move) {
    const int bottom = UI_NAV_TOP - 22;
    if (move == APPS_MOVE_PREVIOUS || move == APPS_MOVE_NEXT)
        return (EpdRect){move == APPS_MOVE_PREVIOUS ? 24 : 532, bottom - 76, 128, 76};
    return (EpdRect){170 + (move - APPS_MOVE_LEFT) * 92, bottom - 72, 68, 68};
}

static void apps_draw_move_arrow(uint8_t *fb, apps_move_t move, int x, int y, uint8_t gray) {
    int dx = (move == APPS_MOVE_RIGHT) - (move == APPS_MOVE_LEFT);
    int dy = (move == APPS_MOVE_DOWN) - (move == APPS_MOVE_UP);
    for (int i = -1; i <= 1; ++i) {
        int px = x - dy * i, py = y + dx * i;
        int tip_x = px + 15 * dx, tip_y = py + 15 * dy;
        epd_draw_line(px - 15 * dx, py - 15 * dy, tip_x, tip_y, gray, fb);
        epd_draw_line(tip_x, tip_y, tip_x - 11 * dx + 10 * dy, tip_y - 11 * dy - 10 * dx, gray, fb);
        epd_draw_line(tip_x, tip_y, tip_x - 11 * dx - 10 * dy, tip_y - 11 * dy + 10 * dx, gray, fb);
    }
}

static void apps_draw_move_card(uint8_t *fb) {
    ui_action_card_t card = apps_move_card();
    EpdRect cell = apps_cell(s_apps_edit_slot % APPS_PER_PAGE);
    EpdRect focus = {cell.x + 1, cell.y + 1, cell.width - 2, cell.height - 2};
    ui_nav_draw_action_card_focused(fb, card, focus);
    ui_nav_close_in(fb, card.close);
    const char *title = UI_MSG("修改位置");
    int title_px = ui_text_fit_px(UI_TEXT_BODY, title, 2 * card.close.x - UI_LOCK_WIDTH - 24,
                                  card.close.height - 12);
    ui_text_fixed_vc(fb, UI_LOCK_WIDTH / 2, card.close.y + card.close.height / 2,
                     title_px, title, EPD_DRAW_ALIGN_CENTER, false);
    for (apps_move_t move = APPS_MOVE_PREVIOUS; move < APPS_MOVE_COUNT; ++move) {
        EpdRect button = apps_move_button(move);
        uint8_t gray = apps_move_target(s_apps_edit_slot, move) >= 0 ? UI_GRAY_BLACK : UI_GRAY_LIGHT;
        int x = button.x + button.width / 2, y = button.y + button.height / 2;
        ui_draw_round_rect(fb, button, button.height / 2, gray);
        if (move == APPS_MOVE_PREVIOUS || move == APPS_MOVE_NEXT) {
            const char *name = move == APPS_MOVE_PREVIOUS ? UI_MSG("上一页") : UI_MSG("下一页");
            int px = ui_text_fit_px(UI_TEXT_CAPTION, name, button.width - 24, button.height - 12);
            ui_text_fixed_vc_gray(fb, x, y, px, name, EPD_DRAW_ALIGN_CENTER, gray / 17, 15);
        } else apps_draw_move_arrow(fb, move, x, y, gray);
    }
}

static void copy_utf8(char *dst, size_t cap, const char *src) {
    size_t n = strlen(src);
    if (n >= cap) {
        n = cap - 1;
        while (n && ((unsigned char)src[n] & 0xc0) == 0x80) --n;
    }
    memcpy(dst, src, n); dst[n] = 0;
}

static bool is_book_path(const char *path) {
    const char *ext = strrchr(path, '.');
    return ext && (!strcasecmp(ext, ".epub") || !strcasecmp(ext, ".txt") || !strcasecmp(ext, ".md"));
}

static bool sibling_path(const char *name, char out[288]) {
    const char *slash = strrchr(s_selected.path, '/');
    if (!slash || strchr(name, '/') || strchr(name, '\\') || strchr(name, ':')) return false;
    size_t parent = (size_t)(slash - s_selected.path);
    if (!name[0] || name[0] == '.' || parent + 1 + strlen(name) >= 288) return false;
    memcpy(out, s_selected.path, parent);
    out[parent] = '/';
    strcpy(out + parent + 1, name);
    return true;
}

static esp_err_t migrate_book_state(const char *old_path, const char *new_path, uint32_t size) {
    if (!is_book_path(old_path)) return ESP_OK;
    book_epub_metadata_forget(old_path);
    book_epub_metadata_forget(new_path);
    book_epub_metadata_schedule(new_path,record_store_media_epoch());
    book_progress_t progress = {0};
    bool had_progress = book_progress_load(old_path, size, &progress);
    char last[BOOK_STORE_PATH_MAX] = {0};
    bool was_last = book_progress_last_path(last, sizeof(last)) && !strcmp(last, old_path);
    esp_err_t err=had_progress?book_progress_save(new_path,&progress):ESP_OK;
    if(err==ESP_OK&&was_last)err=book_progress_set_last_path(new_path);
    if(err==ESP_OK)err=book_progress_forget(old_path);
    if(err==ESP_OK)err=book_title_clear(old_path);
    return err;
}

// 文档事务由专用服务维护；普通文件操作不能拆散正文、图片和索引。/ Generic file operations must not split document bodies, assets and indexes.
// 标准根目录不可改名/移动/删除；其内部文件仍按各自规则管理。/ Protect fixed roots, retaining normal management of their contents.
static bool fixed_media_root(const char *path) {
    return path && fixed_media_note(path)!=NULL;
}
static bool if_managed_path(const char *path) {
    if (strncasecmp(path, "/sdcard/", 8)) return false;
    path += 8;
    static const char *const roots[] = {"markdown", ".pico-sync", ".pico-cloud", ".index"};
    for (size_t i = 0; i < sizeof(roots) / sizeof(roots[0]); ++i) {
        size_t n = strlen(roots[i]);
        if (!strncasecmp(path, roots[i], n) && (!path[n] || path[n] == '/')) return true;
    }
    return false;
}

static bool if_managed_document(const file_item_t *item) {
    return !item->is_dir&&document_store_local_path(item->path);
}
static bool may_contain_fonts(const file_item_t *item){
    return item->is_dir||supported(2,item->name);
}
static bool selected_font_in_use(void){
    if(!may_contain_fonts(&s_selected))return false;
    const char *active=ttf_font_path();
    size_t len=strlen(s_selected.path);
    return file_references_font_in_use(s_selected.path)||
        (ttf_font_ready()&&!strncasecmp(active,s_selected.path,len)&&(!active[len]||active[len]=='/'));
}

static esp_err_t copy_selected_item(char out_name[128]) {
    if (if_managed_path(s_selected.path)) return ESP_ERR_NOT_SUPPORTED;
    const char *dot = s_selected.is_dir ? NULL : strrchr(s_selected.name, '.');
    size_t stem_len = dot && dot != s_selected.name ? (size_t)(dot - s_selected.name) : strlen(s_selected.name);
    char stem[100], candidate[128], destination[288];
    if (stem_len >= sizeof(stem)) stem_len = sizeof(stem) - 1;
    memcpy(stem, s_selected.name, stem_len); stem[stem_len] = 0;
    const char *ext = dot && dot != s_selected.name ? dot : "";
    for (int number = 1; number < 100; ++number) {
        int used = number == 1 ? ui_snprintf(candidate, sizeof(candidate), UI_MSG("%s 副本%s"), stem, ext) :
            ui_snprintf(candidate, sizeof(candidate), UI_MSG("%s 副本 %d%s"), stem, number, ext);
        if (used < 0 || used >= (int)sizeof(candidate)) return ESP_ERR_INVALID_SIZE;
        if (!sibling_path(candidate, destination)) return ESP_ERR_INVALID_ARG;
        struct stat exists;
        if (stat(destination, &exists) != 0) {
            if (errno == ENOENT) break;
            return ESP_FAIL;
        }
        if (number == 99) return ESP_ERR_INVALID_SIZE;
    }
    read_pico_sd_get_info(&s_sd);
    if (!s_sd.mounted) return ESP_ERR_INVALID_STATE;
    esp_err_t err = file_tree_copy(s_selected.path, destination, s_sd.free_bytes);
    if (err != ESP_OK) return err;
    copy_utf8(out_name, 128, candidate);
    storage_files_changed(NULL,destination);
    return ESP_OK;
}

static esp_err_t finish_file_edit(bool released_font){
    char previous[TTF_FONT_PATH_MAX];copy_utf8(previous,sizeof(previous),app_settings_system_font_path());
    esp_err_t err=file_references_finish();
    if(released_font||strcmp(previous,app_settings_system_font_path())) {
        ttf_font_scan();
        app_font_activate_system();
    }
    return err;
}
static esp_err_t begin_file_edit(const char *source,const char *target,bool *done,bool reset_fonts){
    char previous[TTF_FONT_PATH_MAX];copy_utf8(previous,sizeof(previous),app_settings_system_font_path());
    esp_err_t err=reset_fonts?file_references_begin_reset_fonts(source,target,done):
                              file_references_begin(source,target,done);
    if(strcmp(previous,app_settings_system_font_path()))app_font_activate_system();
    return err;
}

static void notify_moved_tree(const char *old_path, const char *new_path, unsigned depth) {
    if (depth > 8) return;
    struct stat st;
    if (stat(new_path, &st)) return;
    if (S_ISREG(st.st_mode)) {
        if(migrate_book_state(old_path, new_path,
            st.st_size >= 0 && (uint64_t)st.st_size <= UINT32_MAX ? (uint32_t)st.st_size : 0)!=ESP_OK)
            file_notice(UI_MSG("保存失败，请重试"));
        return;
    }
    if (!S_ISDIR(st.st_mode)) return;
    DIR *dir = opendir(new_path);
    if (!dir) return;
    char *paths = heap_caps_malloc(576, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!paths) { closedir(dir); return; }
    char *old_child = paths, *new_child = paths + 288;
    struct dirent *entry;
    while ((entry = readdir(dir))) {
        if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..")) continue;
        if (ui_snprintf(old_child, 288, "%s/%s", old_path, entry->d_name) >= 288 ||
            ui_snprintf(new_child, 288, "%s/%s", new_path, entry->d_name) >= 288) continue;
        notify_moved_tree(old_child, new_child, depth + 1);
    }
    free(paths);
    closedir(dir);
}

static void file_deleted(const char *path, bool directory, void *ctx) {
    (void)ctx;
    if (directory) return;
    book_epub_metadata_forget(path);
    if(!strncmp(path,DOCUMENT_ROOT"/",17)&&strrchr(path,'.')&&!strcasecmp(strrchr(path,'.'),".md"))(void)document_store_delete(path);
    if (is_book_path(path)) (void)book_progress_forget(path);
    (void)book_title_clear(path);

}

static void repair_deleted_directories(void) {
    struct stat st;
    if (stat(app_settings_books_dir(), &st) || !S_ISDIR(st.st_mode)) {
        (void)mkdir("/sdcard/books", 0775);
        (void)app_settings_set_books_dir("/sdcard/books");
    }
    if (stat(app_settings_fonts_dir(), &st) || !S_ISDIR(st.st_mode)) {
        (void)mkdir("/sdcard/fonts", 0775);
        (void)app_settings_set_fonts_dir("/sdcard/fonts");
        ttf_font_scan();
    }
}

static bool moving_documents(void){
    return s_batch_move?s_batch_count&&if_managed_document(&s_batch_items[0]):if_managed_document(&s_selected);
}
static const char *move_root(void){return moving_documents()?DOCUMENT_ROOT:"/sdcard";}
static void start_move(bool batch) {
    s_batch_move=batch;
    s_move_origin_folder = s_folder;
    s_move_origin_page = s_page;
    copy_utf8(s_move_origin_dir, sizeof(s_move_origin_dir), s_dir);
    copy_utf8(s_dir, sizeof(s_dir), move_root());
    s_folder = 3;
    s_view = FILE_VIEW_MOVE;
    scan_folder(3);
}

static void leave_move(bool changed) {
    bool keep_page=s_batch_move||!changed;
    s_batch_move=false;
    s_folder = s_move_origin_folder;
    copy_utf8(s_dir, sizeof(s_dir), s_move_origin_dir);
    s_view = FILE_VIEW_LIST;
    s_page=keep_page?s_move_origin_page:0;
    rescan_current();
    int last=s_count?(s_count-1)/visible_rows():0;
    if(keep_page)s_page=s_move_origin_page<last?s_move_origin_page:last;
}

static const char *move_item(const file_item_t *item,bool *changed){
    if(app_font_path_protected(item->path))return UI_MSG("系统字体不可修改");
    if(fixed_media_root(item->path))return UI_MSG("系统目录不可修改");
    char destination[288];
    if(ui_snprintf(destination,sizeof(destination),"%s/%s",s_dir,item->name)>=sizeof(destination))return UI_MSG("目标路径过长");
    if(!strcasecmp(destination,item->path))return UI_MSG("已在此文件夹");
    if(if_managed_document(item)){
        esp_err_t err=document_store_move(item->path,destination,changed);
        return err==ESP_OK?NULL:err==ESP_ERR_INVALID_STATE?UI_MSG("目标已有同名项目"):
            *changed?UI_MSG("文件已变更，关联设置未完成，请重试"):UI_MSG("移动失败，请检查 TF 卡");
    }
    if(if_managed_path(item->path)||if_managed_path(s_dir))return UI_MSG("文档目录请通过坚果云同步管理");
    bool done=false;
    esp_err_t err=begin_file_edit(item->path,destination,&done,may_contain_fonts(item));
    if(err!=ESP_OK)return err==ESP_ERR_INVALID_STATE?UI_MSG("目标已有同名项目"):UI_MSG("关联设置保存失败，请重试");
    bool released_font=!done&&ttf_font_release_path(item->path);
    if(!done)err=file_tree_move(item->path,destination);
    *changed=err==ESP_OK;
    esp_err_t refs=finish_file_edit(released_font);
    if(refs!=ESP_OK)return UI_MSG("文件已变更，关联设置未完成，请重试");
    if(err!=ESP_OK)return err==ESP_ERR_INVALID_STATE?UI_MSG("目标已有同名项目"):UI_MSG("移动失败，请检查 TF 卡");
    if(item->is_dir)notify_moved_tree(item->path,destination,0);
    else if(migrate_book_state(item->path,destination,item->size<0||item->size>UINT32_MAX?0:(uint32_t)item->size)!=ESP_OK)
        return UI_MSG("文件已移动，阅读记录未完全更新");
    return NULL;
}
static app_redraw_t move_selected(void) {
    read_pico_sd_get_info(&s_sd);
    if(!s_sd.mounted){file_notice(UI_MSG("TF 卡不可用"));return APP_REDRAW_PAGE;}
    bool changed=false;
    const char *error=move_item(&s_selected,&changed);
    if(changed)storage_files_changed(s_selected.path,s_dir);
    if(error){if(changed)leave_move(true);file_notice(error);return APP_REDRAW_PAGE;}
    leave_move(true);
    file_notice(UI_MSG("移动完成"));
    return APP_REDRAW_PAGE;
}

void app_files_request_folder(int folder) {
    if (folder >= 0 && folder < 3) s_requested_folder = folder;
}

static bool supported(int folder, const char *name) {
    if (!name[0] || name[0] == '.' || !strncmp(name, "._", 2)) return false;
    const char *ext = strrchr(name, '.');
    if (!ext) return false;
    if (folder == 0) return !strcasecmp(ext, ".epub") || !strcasecmp(ext, ".txt") || !strcasecmp(ext, ".md");
    if (folder == 1) return !strcasecmp(ext, ".jpg") || !strcasecmp(ext, ".jpeg") || !strcasecmp(ext, ".png");
    return !strcasecmp(ext, ".ttf");
}

#include "storage_overview.h"

static int compare_files(const void *left, const void *right) {
    const file_item_t *a = left, *b = right;
    if (a->is_dir != b->is_dir) return a->is_dir ? -1 : 1;
    return strcasecmp(a->name, b->name);
}

static void scan_folder(int folder) {
    clear_thumbnails();
    if (!files_alloc()) return;
    s_count = s_page = 0;
    s_message[0] = 0;
    read_pico_sd_get_info(&s_sd);
    if (!s_sd.mounted) { file_notice(UI_MSG("TF 卡尚未挂载")); return; }
    const char *root = folder_root(folder);
    DIR *dir = opendir(root);
    if (!dir) { file_notice(UI_MSG("目录不存在：%.60s"), root); return; }
    struct dirent *entry;
    while (s_count < FILE_MAX && (entry = readdir(dir))) {
        if (entry->d_name[0] == '.' || !strncmp(entry->d_name, "._", 2)) continue;
        file_item_t *item = &s_files[s_count];
        if (ui_snprintf(item->path, sizeof(item->path), "%s/%s", root, entry->d_name) >= sizeof(item->path)) continue;
        struct stat st;
        bool is_dir = false, is_file = false;
        if (!stat(item->path, &st)) {
            is_dir = S_ISDIR(st.st_mode);
            is_file = S_ISREG(st.st_mode);
            item->size = st.st_size;
        } else {
            DIR *probe = opendir(item->path);
            if (probe) { is_dir = true; item->size = 0; closedir(probe); }
        }
        if (!is_dir && !is_file) continue;
        if(s_picker&&!is_dir&&!supported(1,entry->d_name))continue;
        if(s_picker&&s_picker_reading_cover&&!is_dir&&!reading_cover_card_path_valid(item->path))continue;
        if (s_view == FILE_VIEW_MOVE && !is_dir) continue;
        if(s_view==FILE_VIEW_MOVE&&moving_documents()&&!document_store_local_directory(item->path))continue;
        if (folder != 3 && (!is_file || !supported(folder, entry->d_name))) continue;
        if (strnlen(entry->d_name, sizeof(item->name)) >= sizeof(item->name)) continue;
        strcpy(item->name, entry->d_name);
        item->is_dir = is_dir;
        ++s_count;
    }
    if(s_picker&&s_count==FILE_MAX&&readdir(dir))file_notice(UI_MSG("文件过多，请使用子目录"));
    closedir(dir);
    qsort(s_files, s_count, sizeof(s_files[0]), compare_files);
}

static void rescan_current(void) {
    int page=s_page;
    scan_folder(s_folder >= 0 ? s_folder : 3);
    if(!batch_kind())return;
    for(unsigned i=s_batch_count;i>0;--i){
        bool found=false;
        for(int row=0;row<s_count;++row)if(!strcmp(s_files[row].path,s_batch_items[i-1].path)){
            s_batch_items[i-1]=s_files[row];found=true;break;
        }
        if(!found)batch_remove(i-1);
    }
    int last=s_count?(s_count-1)/visible_rows():0;
    s_page=page<last?page:last;
}

static bool delete_batch_item(const file_item_t *item,bool *changed){
    if(if_managed_document(item)){
        esp_err_t err=document_store_delete(item->path);
        struct stat st;
        *changed=!stat(item->path,&st)?false:errno==ENOENT;
        return err==ESP_OK&&book_title_clear(item->path)==ESP_OK;
    }
    bool done=false;
    if(begin_file_edit(item->path,NULL,&done,false)!=ESP_OK)return false;
    esp_err_t err=ESP_OK;
    bool removed=done;
    if(!done){
        const char *root=app_settings_books_dir();
        size_t len=strlen(root);
        if(!strncmp(item->path,root,len)&&item->path[len]=='/'&&!strchr(item->path+len+1,'/')){
            err=book_store_delete(item->path,&removed);
        }else{
            err=file_tree_delete(item->path,NULL,NULL);
            removed=err==ESP_OK;
            if(removed)err=book_progress_forget(item->path);
        }
    }
    *changed=removed;
    if (removed) book_epub_metadata_forget(item->path);
    esp_err_t refs=finish_file_edit(false);
    esp_err_t title=removed?book_title_clear(item->path):ESP_OK;
    return err==ESP_OK&&refs==ESP_OK&&title==ESP_OK;
}
static bool batch_item_current(const file_item_t *item){
    struct stat st;
#ifdef ESP_PLATFORM
    int result=stat(item->path,&st);
#else
    int result=lstat(item->path,&st);
#endif
    return result==0&&S_ISREG(st.st_mode)&&st.st_size==item->size;
}
static app_redraw_t batch_apply(bool move){
    read_pico_sd_get_info(&s_sd);
    if(!s_sd.mounted){file_notice(UI_MSG("TF 卡不可用"));return APP_REDRAW_PAGE;}
    if(move){
        if(moving_documents()?!document_store_local_directory(s_dir):if_managed_path(s_dir)){
            file_notice(UI_MSG("文档目录请通过坚果云同步管理"));return APP_REDRAW_PAGE;
        }
        const char *origin=s_move_origin_folder==0?app_settings_books_dir():s_move_origin_dir;
        if(!strcasecmp(origin,s_dir)){file_notice(UI_MSG("已在此文件夹"));return APP_REDRAW_PAGE;}
    }
    unsigned succeeded=0,failed=0;
    bool any_changed=false;
    unsigned changed_categories=0;
    for(unsigned i=0;i<s_batch_count;++i){
        const file_item_t *item=&s_batch_items[i];
        bool changed=false;
        bool ok=batch_item_current(item)&&(move?move_item(item,&changed)==NULL:delete_batch_item(item,&changed));
        any_changed|=changed;
        if(changed)changed_categories|=storage_path_categories(item->path);
        if(ok)++succeeded;else ++failed;
    }
    if(any_changed)storage_notify_changed(changed_categories | (move ? storage_path_categories(s_dir) : 0));
    if(move)leave_move(any_changed);
    else{s_view=FILE_VIEW_LIST;s_batch_delete=false;rescan_current();}
    file_notice(UI_MSG("成功 %u 个，失败 %u 个"),succeeded,failed);
    return APP_REDRAW_PAGE;
}

// 列表行的文件夹 / 文档图标，来自 Lucide；盒子 46 像素，中心对到原来的图形中心。
// Lucide folder / file marks for list rows; a 46 px box centred on the old artwork.
#define FILE_ICON_PX 46

static void file_icon(uint8_t *fb, int x, int y, const file_item_t *item) {
    ui_draw_icon(
        fb, x + 21, y + 21, FILE_ICON_PX,
        item->is_dir ? (image_tree(item->path)>=0?UI_ICON_FOLDER_IMAGE:UI_ICON_FOLDER) : UI_ICON_FILE, UI_GRAY_BLACK
    );
}

static void render_grid(uint8_t *fb){
    for(int row=0;row<visible_rows();++row){int index=s_page*visible_rows()+row;if(index>=s_count)break;
        const file_item_t *item=&s_files[index];EpdRect cell=grid_cell(row);
        int text_height=ui_text_line_height(UI_TEXT_CAPTION);
        EpdRect box={cell.x+6,cell.y+6,cell.width-12,cell.height-text_height-24};
        const file_thumb_t *thumb=&s_thumbs[row];
        if(!file_thumbnail_draw(fb,box,thumb->pixels,thumb->width,thumb->height))
            ui_draw_icon(fb,box.x+box.width/2,box.y+box.height/2,72,item->is_dir?(thumb->image_folder?UI_ICON_FOLDER_IMAGE:UI_ICON_FOLDER):(supported(1,item->name)?UI_ICON_IMAGE:UI_ICON_FILE),item->is_dir?UI_GRAY_BLACK:0x88);
        epd_draw_rect(box,UI_GRAY_ITEM_LINE,fb);
        if(picker_current(item))for(int d=2;d<=4;d++)epd_draw_rect((EpdRect){box.x-d,box.y-d,box.width+2*d,box.height+2*d},UI_GRAY_BLACK,fb);
        char name[128];ui_snprintf(name,sizeof(name),"%s",item->name);
        while(*name&&ui_text_fixed_width_px(ui_text_effective_px(UI_TEXT_CAPTION),name)>box.width){size_t n=strlen(name)-1;while(n&&((unsigned char)name[n]&0xc0)==0x80)--n;name[n]=0;}
        ui_text_vc(fb,cell.x+cell.width/2,box.y+box.height+text_height/2+6,UI_TEXT_CAPTION,name,EPD_DRAW_ALIGN_CENTER,false);
    }
}

static void file_detail(char *dst, size_t cap, const file_item_t *item) {
    if (item->is_dir) ui_snprintf(dst, cap, UI_MSG("文件夹"));
    else if (item->size >= 1024 * 1024) ui_snprintf(dst, cap, "%.1f MB", item->size / 1048576.0);
    else if (item->size >= 1024) ui_snprintf(dst, cap, "%.1f KB", item->size / 1024.0);
    else ui_snprintf(dst, cap, "%lld B", (long long)item->size);
}
enum { FILE_PAGER_LABEL_WIDTH=106, FILE_PAGER_GAP=20, FILE_ACTION_WIDTH=206 };
static EpdRect batch_button_rect(void){
    int left=(UI_LOCK_WIDTH-FILE_PAGER_LABEL_WIDTH-FILE_PAGER_GAP-FILE_ACTION_WIDTH)/2;
    return(EpdRect){left+FILE_PAGER_LABEL_WIDTH+FILE_PAGER_GAP,UI_NAV_PAGER_TOP+14,FILE_ACTION_WIDTH,48};
}
static void draw_batch_footer(uint8_t *fb,int pages){
    EpdRect r=batch_button_rect();
    int y=r.y+r.height/2;
    char position[24];
    ui_snprintf(position,sizeof(position),"%02d/%02d",s_page+1,pages);
    int page_px=ui_text_fit_px(UI_TEXT_CAPTION,position,FILE_PAGER_LABEL_WIDTH,36);
    ui_text_fixed_vc(fb,r.x-FILE_PAGER_GAP-FILE_PAGER_LABEL_WIDTH/2,y,page_px,position,EPD_DRAW_ALIGN_CENTER,false);
    ui_draw_icon(fb,58,y,28,UI_ICON_CHEVRON_LEFT,s_page?UI_GRAY_BLACK:UI_GRAY_LIGHT);
    ui_draw_icon(fb,626,y,28,UI_ICON_CHEVRON_RIGHT,s_page+1<pages?UI_GRAY_BLACK:UI_GRAY_LIGHT);
    const char *label=s_batch_count>1?UI_MSG("批量操作"):UI_MSG("操作");
    ui_draw_round_rect(fb,r,18,s_batch_count?UI_GRAY_BLACK:UI_GRAY_LIGHT);
    int px=ui_text_fit_px(UI_TEXT_BODY,UI_MSG("批量操作"),r.width-20,r.height-14);
    ui_text_fixed_vc_gray(fb,r.x+r.width/2,y,px,label,EPD_DRAW_ALIGN_CENTER,s_batch_count?UI_INK_BLACK:9,UI_INK_WHITE);
}
static void fit_name(char *name, int px, int width) {
    px = ui_text_effective_px(px);
    while (*name && ui_text_fixed_width_px(px, name) > width) {
        size_t n = strlen(name) - 1;
        while (n && ((unsigned char)name[n] & 0xc0) == 0x80) --n;
        name[n] = 0;
    }
}

static void draw_folder_summary(uint8_t *fb) {
    char path[sizeof(s_dir)+32], summary[80];
    ui_snprintf(path, sizeof(path), UI_MSG("TF卡%s"), folder_root(s_folder) + 7);
    int folders = 0;
    for (int i = 0; i < s_count; ++i) folders += s_files[i].is_dir;
    ui_snprintf(summary, sizeof(summary), UI_MSG("%d个文件夹 · %d个文件"), folders, s_count-folders);
    int px = ui_text_effective_px(UI_TEXT_CAPTION);
    fit_name(path, UI_TEXT_CAPTION, 612 - ui_text_fixed_width_px(px, summary) - 20);
    const int top = UI_SUBPAGE_RULE_Y + UI_SECTION_LINE_HEIGHT + 5;
    ui_text_fixed_ink_top(fb, 36, top, px, path, EPD_DRAW_ALIGN_LEFT);
    ui_text_fixed_ink_top(fb, 648, top, px, summary, EPD_DRAW_ALIGN_RIGHT);
}


static void editor_start(void) {
    if (strlen(s_selected.name) >= sizeof(s_editor)) {
        file_notice(UI_MSG("名称过长，无法在设备上编辑"));
        return;
    }
    copy_utf8(s_editor, sizeof(s_editor), s_selected.name);
    s_editor_ext[0] = 0;
    char *dot = strrchr(s_editor, '.');
    if (!s_selected.is_dir && dot && dot != s_editor) {
        copy_utf8(s_editor_ext, sizeof(s_editor_ext), dot);
        *dot = 0;
    }
    s_editor_notice[0]=0;
    ui_text_input_open(&s_text_input,s_editor,sizeof(s_editor),true,false,UI_INPUT_CHINESE);
    s_text_input.suffix=s_editor_ext;
    s_view = FILE_VIEW_RENAME;
}







// 打开卡片时探测壁纸资格，绘制时复用结果。/ Check wallpaper eligibility on opening and reuse it when rendering.
static void probe_wallpaper_action(void){
    s_wallpaper_eligible=false;
    if(s_selected.is_dir||!supported(1,s_selected.name)||s_selected.size<=0||s_selected.size>2*1024*1024)return;
    s_wallpaper_eligible=ui_wallpaper_eligible(s_selected.path);
}
static bool selected_wallpaper_image(void){return s_wallpaper_eligible;}
static ui_action_card_t file_card(void) {
    int extra = s_confirm ? (s_confirm==FILE_CONFIRM_DELETE&&s_confirm_font?3:2)*ui_text_line_height(UI_TEXT_CAPTION)+32 :
                selected_wallpaper_image() ? ui_nav_action_height() : 0;
    return ui_nav_action_card(extra);
}
static EpdRect wallpaper_action_rect(void){
    ui_action_card_t card = file_card();
    return (EpdRect){24, card.top+card.header_height+card.path_height, 636, ui_nav_action_height()};
}
static void render_actions(uint8_t *fb){
    ui_action_card_t card = file_card();
    int top=card.top,path_y=top+card.header_height;
    ui_nav_draw_action_card(fb, card);
    file_icon(fb,36,top+20,&s_selected);
    EpdRect close=card.close;ui_text_fixed_vc(fb,close.x+close.width/2,close.y+close.height/2,36,"×",EPD_DRAW_ALIGN_CENTER,false);
    char name[128];copy_utf8(name,sizeof(name),s_selected.name);fit_name(name,UI_TEXT_BODY,close.x-102-16);
    ui_text_vc(fb,102,top+20+ui_text_line_height(UI_TEXT_BODY)/2,UI_TEXT_BODY,name,EPD_DRAW_ALIGN_LEFT,false);
    char detail[48];file_detail(detail,sizeof(detail),&s_selected);
    ui_text_vc(fb,102,top+20+ui_text_line_height(UI_TEXT_BODY)+ui_text_line_height(UI_TEXT_CAPTION)/2,UI_TEXT_CAPTION,detail,EPD_DRAW_ALIGN_LEFT,false);
    char path[288];copy_utf8(path,sizeof(path),s_selected.path);fit_name(path,UI_TEXT_CAPTION,612);
    ui_text_vc(fb,36,path_y+card.path_height/2,UI_TEXT_CAPTION,path,EPD_DRAW_ALIGN_LEFT,false);
    if(s_confirm){
        int caption=ui_text_line_height(UI_TEXT_CAPTION),cy=path_y+card.path_height+caption;
        if(s_confirm_font){
            const char *warning=UI_MSG("字体正在被使用，修改将退回默认字体");
            int px=ui_text_fit_px(UI_TEXT_CAPTION,warning,612,caption);
            ui_text_fixed_vc(fb,342,cy,px,warning,EPD_DRAW_ALIGN_CENTER,false);
            cy+=caption;
        }
        if(s_confirm==FILE_CONFIRM_DELETE)
            ui_text_vc(fb,342,cy,UI_TEXT_CAPTION,s_selected.is_dir?UI_MSG("将删除文件夹内所有内容，无法恢复"):UI_MSG("删除后无法恢复，是否继续？"),EPD_DRAW_ALIGN_CENTER,false);
        const char *labels[]={UI_MSG("取消"),s_confirm==FILE_CONFIRM_MOVE?UI_MSG("继续移动"):UI_MSG("确认删除")};
        ui_nav_draw_action_row(fb,labels,2);
    }else{
        if(selected_wallpaper_image()){
            EpdRect r=wallpaper_action_rect();ui_hairline(fb,r.y,36,612,UI_GRAY_ITEM_LINE);
            ui_text_vc(fb,342,r.y+r.height/2,UI_TEXT_BODY,UI_MSG("设为息屏壁纸"),EPD_DRAW_ALIGN_CENTER,false);
        }
        static const char *const labels[]={UI_MSG("重命名"),UI_MSG("复制"),UI_MSG("移动"),UI_MSG("删除")};
        ui_nav_draw_action_row(fb, labels, 4);
    }
}

static ui_action_card_t batch_card(void){
    int caption=ui_text_line_height(UI_TEXT_CAPTION);
    return ui_nav_action_card(s_batch_delete?0:-caption-24);
}
static uint64_t batch_total_bytes(void){
    uint64_t bytes=0;
    for(unsigned i=0;i<s_batch_count;++i)if(s_batch_items[i].size>0)bytes+=(uint64_t)s_batch_items[i].size;
    return bytes;
}
static void render_batch_actions(uint8_t *fb){
    ui_action_card_t card=batch_card();
    ui_nav_draw_action_card(fb,card);
    ui_draw_icon(fb,57,card.top+41,46,UI_ICON_FILE,UI_GRAY_BLACK);
    ui_nav_close_in(fb,card.close);
    char title[48],size[48];
    ui_snprintf(title,sizeof(title),UI_MSG("%u 个文件"),s_batch_count);
    ui_snprintf(size,sizeof(size),UI_MSG("共 %.1f KB"),batch_total_bytes()/1024.0);
    int body=ui_text_line_height(UI_TEXT_BODY),caption=ui_text_line_height(UI_TEXT_CAPTION);
    ui_text_vc(fb,102,card.top+20+body/2,UI_TEXT_BODY,title,EPD_DRAW_ALIGN_LEFT,false);
    ui_text_vc(fb,102,card.top+20+body+caption/2,UI_TEXT_CAPTION,size,EPD_DRAW_ALIGN_LEFT,false);
    if(s_batch_delete)
        ui_text_vc(fb,342,card.top+card.header_height+card.path_height/2,UI_TEXT_CAPTION,
                   UI_MSG("删除后无法恢复，是否继续？"),EPD_DRAW_ALIGN_CENTER,false);
    const char *labels[]={s_batch_delete?UI_MSG("取消"):UI_MSG("移动"),s_batch_delete?UI_MSG("确认删除"):UI_MSG("删除")};
    ui_nav_draw_action_row(fb,labels,2);
}

static void render_rename(uint8_t *fb) {
    ui_text_input_draw(fb,&s_text_input,UI_MSG("重命名"),UI_MSG("文件扩展名保持不变"),s_editor_ext,UI_MSG("完成"),"");
}

enum { FONT_PREVIEW_MIN=24, FONT_PREVIEW_MAX=72, FONT_PREVIEW_LEFT=64, FONT_PREVIEW_RIGHT=620 };
static const EpdRect font_preview_area={0,208,UI_LOCK_WIDTH,660};
static const EpdRect font_slider={36,760,612,84};
typedef enum { FONT_APPLY_SYSTEM, FONT_APPLY_READING, FONT_APPLY_COUNT } font_apply_target_t;
static EpdRect font_apply_rect(int index){
    const int gap=12, width=(UI_LOCK_WIDTH-72-gap)/FONT_APPLY_COUNT;
    int x=ttf_coverage_latin_only(s_font_preview_coverage)?(UI_LOCK_WIDTH-width)/2:36+index*(width+gap);
    return(EpdRect){x,1080,width,90};
}
static bool file_tapped(EpdRect rect,const ui_gesture_event_t *ev){
    return ui_rect_hit(rect,ev->x0,ev->y0)&&ui_rect_hit(rect,ev->x,ev->y);
}
static void font_preview_sample(void *ctx){
    uint8_t *fb=ctx;
    const char *lines[]={"墨水屏上的阅读","Aa Bb Cc 012345"};
    int drawn=0;
    for(unsigned i=0;i<sizeof(lines)/sizeof(lines[0]);++i){
        if(!ttf_font_has_text(lines[i]))continue;
        int above=0,below=0,px=s_font_preview_px;
        while(px>FONT_PREVIEW_MIN&&ttf_text_width_px(px,lines[i])>612)--px;
        ttf_measure_line_px(px,lines[i],&above,&below);
        ttf_draw_text_px(fb,342,310+drawn*116+(above-below)/2,px,lines[i],
                         EPD_DRAW_ALIGN_CENTER,UI_INK_BLACK,UI_INK_WHITE);
        ++drawn;
    }
}
static void render_font_sample_and_slider(uint8_t *fb){
    if(!ttf_font_with_preview(s_selected.path,font_preview_sample,fb))
        ui_text_vc(fb,342,310,UI_TEXT_BODY,UI_MSG("字体无法加载"),EPD_DRAW_ALIGN_CENTER,false);
    ui_hairline(fb,624,36,612,UI_GRAY_ITEM_LINE);
    char size[32];ui_snprintf(size,sizeof(size),"%s %d px",UI_MSG("预览字号"),s_font_preview_px);
    ui_text_vc(fb,342,716,UI_TEXT_BODY,size,EPD_DRAW_ALIGN_CENTER,false);
    int y=font_slider.y+font_slider.height/2;
    int knob=FONT_PREVIEW_LEFT+(s_font_preview_px-FONT_PREVIEW_MIN)*(FONT_PREVIEW_RIGHT-FONT_PREVIEW_LEFT)/(FONT_PREVIEW_MAX-FONT_PREVIEW_MIN);
    epd_fill_rect((EpdRect){FONT_PREVIEW_LEFT,y-2,FONT_PREVIEW_RIGHT-FONT_PREVIEW_LEFT,4},0xb0,fb);
    epd_fill_rect((EpdRect){FONT_PREVIEW_LEFT,y-2,knob-FONT_PREVIEW_LEFT,4},UI_GRAY_BLACK,fb);
    epd_fill_circle(knob,y,13,UI_GRAY_BLACK,fb);
}
static bool font_preview_can_apply(void){
    return s_font_preview_coverage!=0&&app_font_path_valid(s_selected.path);
}
static void render_font_preview(uint8_t *fb){
    char stem[128];copy_utf8(stem,sizeof(stem),s_selected.name);
    char *ext=strrchr(stem,'.');if(ext)*ext=0;
    const char *name=ttf_font_localized_name(stem);
    int title_px=ui_text_fit_px(UI_TEXT_TITLE,name,480,64);
    ui_nav_subpage_header(fb,name,title_px);
    render_font_sample_and_slider(fb);
    bool latin_only=ttf_coverage_latin_only(s_font_preview_coverage);
    const char *labels[]={UI_MSG("系统字体"),
                          latin_only?UI_MSG("英文阅读字体"):UI_MSG("阅读字体")};
    int first_target=latin_only?FONT_APPLY_READING:FONT_APPLY_SYSTEM;
    bool enabled=font_preview_can_apply();
    int px=ui_text_effective_px(UI_TEXT_BODY);
    EpdRect first=font_apply_rect(first_target);
    const char *prompt=app_font_path_valid(s_selected.path)?UI_MSG("设为"):UI_MSG("请将字体移到 fonts 根目录");
    ui_text_vc(fb,UI_LOCK_WIDTH/2,first.y-60,enabled?UI_TEXT_BODY:UI_TEXT_CAPTION,prompt,EPD_DRAW_ALIGN_CENTER,false);
    for(int i=first_target;i<FONT_APPLY_COUNT;++i){
        int fit=ui_text_fit_px(UI_TEXT_BODY,labels[i],first.width-24,first.height-20);
        if(fit<px)px=fit;
    }
    for(int i=first_target;i<FONT_APPLY_COUNT;++i){
        EpdRect r=font_apply_rect(i);
        ui_draw_round_rect(fb,r,24,enabled?UI_GRAY_BLACK:0x99);
        ui_text_fixed_vc_gray(fb,r.x+r.width/2,r.y+r.height/2,px,labels[i],
                              EPD_DRAW_ALIGN_CENTER,enabled?UI_INK_BLACK:9,UI_INK_WHITE);
    }
}

static void render(app_ctx_t *ctx, uint8_t *fb) {
    SHELF_PERF_SCOPE(nav_render_perf,SP_NAV_RENDER,2,s_view);
    if (s_view == FILE_VIEW_ACTIONS || s_view == FILE_VIEW_BATCH) {
        file_view_t restore = s_view;
        s_view = FILE_VIEW_LIST;
        render(ctx, fb);
        s_view = restore;
        if(s_view==FILE_VIEW_BATCH)render_batch_actions(fb);else render_actions(fb);
        return;
    }
    (void)ctx;
    ui_clear_page(fb);
    ui_nav_status(fb);
    if (s_view == FILE_VIEW_RENAME) {
        render_rename(fb);
        return;
    }
    if(s_view==FILE_VIEW_FONT_PREVIEW){render_font_preview(fb);return;}
    if(s_picker&&s_view==FILE_VIEW_WALLPAPER_PREVIEW){picker_render_preview(fb);return;}
    if (s_view == FILE_VIEW_OVERVIEW) {
        storage_draw(fb);
    } else if (s_folder >= 0) {
        if(s_picker)picker_header(fb);
        else ui_nav_subpage_header(fb, s_view == FILE_VIEW_MOVE ? UI_MSG("选择目标文件夹") : names[s_folder], ui_text_effective_px(34));
        if(grid_available()){EpdRect toggle=grid_toggle_rect();ui_draw_icon(fb,toggle.x+toggle.width/2,toggle.y+toggle.height/2,42,grid_active()?UI_ICON_LIST:UI_ICON_LAYOUT_GRID,UI_GRAY_BLACK);}
        draw_folder_summary(fb);
        if (!s_count) ui_text(fb, 36,UI_PAGE_Y(238), 27, s_picker&&s_picker_reading_cover?
            UI_MSG("请将透明 PNG 放入此目录"):UI_MSG("此目录还没有文件"), EPD_DRAW_ALIGN_LEFT, false);
        batch_kind_t kind=batch_kind();
        if(grid_active())render_grid(fb);
        else for (int row = 0; row < visible_rows(); ++row) {
            int index = s_page * visible_rows() + row;
            if (index >= s_count) break;
            int y = UI_PAGE_Y(214) + row * file_row_height();
            char name[128]; ui_snprintf(name, sizeof(name), "%s", s_files[index].name);
            const char *tag = s_files[index].is_dir?root_note(s_files[index].path):NULL;
            int name_width=tag?588-ui_text_fixed_width_px(ui_text_effective_px(UI_TEXT_CAPTION),tag)-24-101:450;
            while (*name && ui_text_fixed_width_px(ui_text_effective_px(UI_TEXT_BODY),name)>name_width) {
                size_t n = strlen(name) - 1;
                while (n && ((unsigned char)name[n] & 0xc0) == 0x80) --n;
                name[n] = 0;
            }
            file_icon(fb, 48, y + 20, &s_files[index]);
            ui_text_vc(fb, 101, y+12+ui_text_line_height(UI_TEXT_BODY)/2, UI_TEXT_BODY, name, EPD_DRAW_ALIGN_LEFT, false);
            char detail[32]; file_detail(detail, sizeof(detail), &s_files[index]);
            ui_text_fixed_vc(fb, 101, y+12+ui_text_line_height(UI_TEXT_BODY)+ui_text_line_height(UI_TEXT_CAPTION)/2, ui_text_effective_px(UI_TEXT_CAPTION), detail, EPD_DRAW_ALIGN_LEFT, false);
            if(tag)ui_text_fixed_vc(fb,588,y+file_row_height()/2,ui_text_effective_px(UI_TEXT_CAPTION),tag,EPD_DRAW_ALIGN_RIGHT,false);
            if (batch_eligible(&s_files[index],kind))
                ui_draw_round_checkbox(fb,625,y+file_row_height()/2,
                                       batch_index(s_files[index].path)>=0,UI_GRAY_BLACK);
            else if(picker_current(&s_files[index]))epd_fill_circle(612,y+file_row_height()/2,6,UI_GRAY_BLACK,fb);
            else ui_text_vc(fb, 640, y+file_row_height()/2, UI_TEXT_BODY, "›", EPD_DRAW_ALIGN_RIGHT, false);
            epd_fill_rect((EpdRect){36,y+file_row_height()-2,612,2},UI_GRAY_ITEM_LINE,fb);
        }
        if (s_view == FILE_VIEW_MOVE) {
            ui_draw_round_rect(fb, (EpdRect){36,UI_PAGE_Y(875), 293, 76}, 8, UI_GRAY_BLACK);
            ui_draw_round_rect(fb, (EpdRect){355,UI_PAGE_Y(875), 293, 76}, 8, UI_GRAY_BLACK);
            ui_text(fb, 182,UI_PAGE_Y(897), 24, UI_MSG("取消移动"), EPD_DRAW_ALIGN_CENTER, false);
            ui_text(fb, 501,UI_PAGE_Y(897), 24, UI_MSG("移动到此处"), EPD_DRAW_ALIGN_CENTER, false);
        }
        if(kind)draw_batch_footer(fb,s_count?(s_count-1)/visible_rows()+1:1);
        else if(s_count>visible_rows()||(s_picker&&s_picker_reading_cover)){
            int pages=s_count?(s_count+visible_rows()-1)/visible_rows():1;
            if(!picker_has_footer_action())ui_nav_draw_pager(fb,s_count,UI_MSG("项"),s_page,pages);
            else{char count[64];ui_snprintf(count,sizeof(count),UI_MSG("%d项 · %02d/%02d"),s_count,s_page+1,pages);int y=file_pager_top()+38;
                ui_text_vc(fb,342,y,UI_TEXT_CAPTION,count,EPD_DRAW_ALIGN_CENTER,false);
                ui_draw_icon(fb,58,y,28,UI_ICON_CHEVRON_LEFT,s_page?0:0x90);ui_draw_icon(fb,626,y,28,UI_ICON_CHEVRON_RIGHT,s_page+1<pages?0:0x90);}
        }
        if(picker_has_footer_action())picker_button(fb,s_picker_rotation?UI_MSG("使用此文件夹"):UI_MSG("使用默认壁纸"),
            !s_picker_rotation||picker_rotation_selectable());
    } else {
        apps_draw(fb);
        if (s_apps_edit_slot >= 0) apps_draw_move_card(fb);
    }
    ui_nav_draw(fb, s_picker?3:2);
}

static void on_enter(app_ctx_t *ctx) {
    s_picker=false;
    batch_reset();
    s_now_ms=ctx->now_ms;ui_nav_notice_clear();s_status_area=(EpdRect){0};
    bool restore=s_image_restore&&s_image_origin.valid&&s_requested_folder<0;s_image_restore=false;
    if(!restore)s_storage_entry[0]=0;
    s_folder = restore?s_image_origin.folder:s_requested_folder;s_requested_folder = -1;
    s_view = FILE_VIEW_LIST;
    s_confirm = FILE_CONFIRM_NONE;
    ui_snprintf(s_dir,sizeof(s_dir),"%s",restore?s_image_origin.dir:"/sdcard");
    s_image_restore_page=restore?s_image_origin.page:-1;
    s_page = s_apps_page = 0; s_scan_pending = true;
    s_apps_edit_slot = -1;
    apps_load_layout();
    read_pico_sd_start_probe();
#ifdef IFINK_NAV_SKIP_UNCHANGED
    s_scan_pending = read_pico_sd_get_info(&s_sd) == ESP_ERR_NOT_FINISHED || s_folder >= 0;
#else
    read_pico_sd_get_info(&s_sd);
#endif
    if (s_folder >= 0) scan_folder(s_folder);
    else { s_count = 0; s_message[0] = 0; }
    if(restore&&s_sd.mounted){int last=s_count?(s_count-1)/visible_rows():0;s_page=s_image_restore_page<last?s_image_restore_page:last;s_image_restore_page=-1;s_scan_pending=false;}
}
static void on_media_lost(app_ctx_t *ctx) {
    s_apps_edit_slot = -1;
    (void)ctx; s_status_area=(EpdRect){0};clear_thumbnails();batch_reset();s_folder = -1; s_count = 0; s_scan_pending = false;
    storage_close_walk();s_storage.initialized=false;s_storage_entry[0]=0;
    if(s_view!=FILE_VIEW_OVERVIEW)s_view=FILE_VIEW_LIST;
    s_confirm = FILE_CONFIRM_NONE;
    read_pico_sd_get_info(&s_sd);
}
static void on_media_ready(app_ctx_t *ctx) {
    (void)ctx;
    s_storage.initialized=false;
    s_scan_pending = true;
}
static app_redraw_t on_tick(app_ctx_t *ctx) {
    s_now_ms=ctx->now_ms;
    if(ui_nav_notice_tick(ctx->now_ms)){
        s_message[0]=0;s_editor_notice[0]=0;
        s_status_area=(EpdRect){0,0,UI_LOCK_WIDTH,UI_STATUS_HEIGHT};
        epd_fill_rect(s_status_area,UI_GRAY_WHITE,ctx->fb);ui_nav_status(ctx->fb);
        return APP_REDRAW_AREA;
    }
    if (!s_scan_pending) return s_view==FILE_VIEW_OVERVIEW ? storage_tick(ctx) : APP_REDRAW_NONE;
#ifdef IFINK_NAV_SKIP_UNCHANGED
    if (s_view == FILE_VIEW_LIST && s_folder < 0) {
        read_pico_sd_info_t info;
        if (read_pico_sd_get_info(&info) == ESP_ERR_NOT_FINISHED) return APP_REDRAW_NONE;
        char before[80], after[80];
        apps_storage_caption(&s_sd,before,sizeof(before));
        s_sd = info;
        apps_storage_caption(&s_sd,after,sizeof(after));
        s_scan_pending = false;
        return strcmp(before,after) ? APP_REDRAW_PAGE : APP_REDRAW_NONE;
    }
#endif
    if (read_pico_sd_get_info(&s_sd) == ESP_ERR_NOT_FINISHED) return APP_REDRAW_NONE;
    s_scan_pending = false;
    if (s_view == FILE_VIEW_OVERVIEW) storage_check_revisions();
    if (s_folder >= 0) scan_folder(s_folder);
    else { s_count = 0; s_message[0] = 0; }
    if(s_image_restore_page>=0){int last=s_count?(s_count-1)/visible_rows():0;s_page=s_image_restore_page<last?s_image_restore_page:last;s_image_restore_page=-1;}
    return APP_REDRAW_PAGE;
}

static void open_selected(app_ctx_t *ctx) {
    const char *ext = strrchr(s_selected.name, '.');
    if (!ext) { file_notice(UI_MSG("没有可用的打开方式")); return; }
    if (!strcasecmp(ext, ".epub") || !strcasecmp(ext, ".txt") || !strcasecmp(ext, ".md")) {
        extern const app_desc_t app_book;
        if (app_book_request_open(s_selected.path)) ctx->request_app = &app_book;
    } else if (!strcasecmp(ext, ".jpg") || !strcasecmp(ext, ".jpeg") || !strcasecmp(ext, ".png")) {
        extern const app_desc_t app_image;
        if(app_image_request_open(s_selected.path)){
            s_image_origin.valid=true;s_image_origin.folder=s_folder;s_image_origin.page=s_page;strlcpy(s_image_origin.dir,s_dir,sizeof(s_image_origin.dir));ctx->request_app=&app_image;
        }
    } else if (!strcasecmp(ext, ".ttf")) {
        if (ttf_font_prepare_preview(s_selected.path)) {
            s_font_preview_px=48;
            s_font_preview_coverage=ttf_font_path_coverage(s_selected.path);
            s_view=FILE_VIEW_FONT_PREVIEW;
        } else file_notice(UI_MSG("字体无法加载"));
    } else file_notice(UI_MSG("没有可用的打开方式"));
}

static void delete_selected(void) {
    if(app_font_path_protected(s_selected.path)){file_notice(UI_MSG("系统字体不可修改"));return;}
    if(fixed_media_root(s_selected.path)){file_notice(UI_MSG("系统目录不可修改"));return;}
    if (if_managed_path(s_selected.path) && !if_managed_document(&s_selected)) {
        s_confirm = FILE_CONFIRM_NONE;
        file_notice(UI_MSG("请在内容页删除文档，图片会随文档清理")); return;
    }
    char old_path[288]; copy_utf8(old_path, sizeof(old_path), s_selected.path);
    bool md=if_managed_document(&s_selected);
    bool done=false;esp_err_t err=begin_file_edit(old_path,NULL,&done,may_contain_fonts(&s_selected));
    if(err!=ESP_OK){file_notice(UI_MSG("关联设置保存失败，请重试"));return;}
    bool released_font=!done&&ttf_font_release_path(old_path);
    if(!done)err=md?document_store_delete(old_path):file_tree_delete(old_path,file_deleted,NULL);
    esp_err_t refs=finish_file_edit(released_font);
    if(refs!=ESP_OK){storage_files_changed(old_path,NULL);file_notice(UI_MSG("文件已变更，关联设置未完成，请重试"));return;}
    if(md&&err==ESP_OK)err=book_title_clear(old_path);
    if (err != ESP_OK) {
        s_confirm = FILE_CONFIRM_NONE;
        repair_deleted_directories();
        storage_files_changed(old_path,NULL);
        rescan_current();
        file_notice(UI_MSG("删除未完成，请检查 TF 卡"));
        return;
    }
    repair_deleted_directories();
    storage_files_changed(old_path,NULL);
    s_view = FILE_VIEW_LIST; s_confirm = FILE_CONFIRM_NONE;
    rescan_current();
    file_notice(s_selected.is_dir ? UI_MSG("文件夹已删除") : UI_MSG("文件已删除"));
}

static app_redraw_t save_rename(void) {
    if(app_font_path_protected(s_selected.path)){file_notice(UI_MSG("系统字体不可修改"));return APP_REDRAW_PAGE;}
    if(fixed_media_root(s_selected.path)){file_notice(UI_MSG("系统目录不可修改"));return APP_REDRAW_PAGE;}
    if (if_managed_path(s_selected.path)) {
        file_notice(UI_MSG("文档重命名请在 Obsidian 中操作")); return APP_REDRAW_PAGE;
    }
    if (s_text_input.pinyin[0]) {
        file_notice(UI_MSG("请先选择候选字"));
        return APP_REDRAW_PAGE;
    }
    char *start = s_editor;
    while (*start == ' ') ++start;
    if (start != s_editor) memmove(s_editor, start, strlen(start) + 1);
    size_t len = strlen(s_editor);
    while (len && (s_editor[len - 1] == ' ' || s_editor[len - 1] == '.')) s_editor[--len] = 0;
    s_text_input.cursor=strlen(s_editor);
    if (!len || strchr(s_editor, '/') || strchr(s_editor, '\\') || strchr(s_editor, ':')) {
        file_notice(UI_MSG("请输入有效文件名"));
        return APP_REDRAW_PAGE;
    }
    char name[128], destination[288];
    if (ui_snprintf(name, sizeof(name), "%s%s", s_editor, s_editor_ext) >= sizeof(name) ||
        !sibling_path(name, destination)) {
        file_notice(UI_MSG("文件名过长"));
        return APP_REDRAW_PAGE;
    }
    if (!strcmp(destination, s_selected.path)) { s_view = FILE_VIEW_ACTIONS; return APP_REDRAW_PAGE; }
    char old_path[288]; copy_utf8(old_path, sizeof(old_path), s_selected.path);
    bool done=false;esp_err_t err=begin_file_edit(old_path,destination,&done,false);
    if(err!=ESP_OK){file_notice(UI_MSG("关联设置保存失败，请重试"));return APP_REDRAW_PAGE;}
    bool released_font=!done&&ttf_font_release_path(old_path);
    if(!done)err=file_tree_move(old_path,destination);
    esp_err_t refs=finish_file_edit(released_font);
    if(err!=ESP_OK||refs!=ESP_OK){
        if(err==ESP_OK)storage_files_changed(old_path,destination);
        file_notice(refs!=ESP_OK?UI_MSG("文件已变更，关联设置未完成，请重试"):UI_MSG("重命名失败，请检查 TF 卡"));
        return APP_REDRAW_PAGE;
    }
    notify_moved_tree(old_path, destination, 0);
    storage_files_changed(old_path,destination);
    copy_utf8(s_selected.path, sizeof(s_selected.path), destination);
    copy_utf8(s_selected.name, sizeof(s_selected.name), name);
    s_view = FILE_VIEW_ACTIONS;
    file_notice(UI_MSG("重命名完成"));
    return APP_REDRAW_PAGE;
}

static app_redraw_t action_gesture(app_ctx_t *ctx, const ui_gesture_event_t *ev) {
    if (ev->type != UI_GESTURE_TAP) return APP_REDRAW_NONE;
    if(!s_confirm&&selected_wallpaper_image()&&file_tapped(wallpaper_action_rect(),ev)){
        // 与设置页目录校验共用8x8试解码；本次整页重绘会覆盖工作缓冲，不额外推屏。
        // Validate with the same 8x8 scratch decode used by Settings; page redraw replaces it without an extra refresh.
        if(!ui_wallpaper_draw(ctx->fb,s_selected.path,(EpdRect){0,0,8,8})){
            file_notice(UI_MSG("图片无法读取，请重新选择"));return APP_REDRAW_PAGE;
        }
        if(app_settings_save_wallpaper_path(s_selected.path)!=ESP_OK){
            file_notice(UI_MSG("壁纸保存失败，请重试"));return APP_REDRAW_PAGE;
        }
        file_notice(UI_MSG("已设为息屏壁纸"));return APP_REDRAW_PAGE;
    }
    int tab=ui_nav_hit(ev->x0,ev->y0);
    if(tab>=0){s_view=FILE_VIEW_LIST;s_confirm=FILE_CONFIRM_NONE;ui_nav_request(ctx,tab);return APP_REDRAW_NONE;}
    ui_action_card_t card = file_card();
    if ((ev->y0 < card.top && ev->y < card.top) || file_tapped(card.close,ev)) {
        s_view = FILE_VIEW_LIST; s_confirm = FILE_CONFIRM_NONE; rescan_current(); return APP_REDRAW_PAGE;
    }
    if (s_confirm) {
        if(file_tapped(ui_nav_action_button(0,2),ev))s_confirm=FILE_CONFIRM_NONE;
        else if(file_tapped(ui_nav_action_button(1,2),ev)){
            if(s_confirm==FILE_CONFIRM_MOVE){s_confirm=FILE_CONFIRM_NONE;start_move(false);}
            else delete_selected();
        }else return APP_REDRAW_NONE;
        return APP_REDRAW_PAGE;
    }
    for(int action=0;action<4;++action)if(file_tapped(ui_nav_action_button(action,4),ev)){
        if(app_font_path_protected(s_selected.path)){file_notice(UI_MSG("系统字体不可修改"));return APP_REDRAW_PAGE;}
        if(fixed_media_root(s_selected.path)){file_notice(UI_MSG("系统目录不可修改"));return APP_REDRAW_PAGE;}
        if (if_managed_path(s_selected.path) && (action < 2 || !if_managed_document(&s_selected))) {
            file_notice(UI_MSG("文档目录由同步管理；删除请在内容页操作"));
            return APP_REDRAW_PAGE;
        }
        if (action == 0) editor_start();
        else if (action == 1) {
            char copied[128] = {0};
            esp_err_t err = copy_selected_item(copied);
            if (err == ESP_OK) file_notice(UI_MSG("已复制：%.74s"), copied);
            else file_notice(err == ESP_ERR_NO_MEM ? UI_MSG("内存不足，复制失败") : UI_MSG("复制失败，请检查空间"));
        } else {
            s_confirm_font=selected_font_in_use();
            if(action==2&&!s_confirm_font)start_move(false);
            else s_confirm=action==2?FILE_CONFIRM_MOVE:FILE_CONFIRM_DELETE;
            s_message[0]=0;
        }
        return ctx->request_app ? APP_REDRAW_NONE : APP_REDRAW_PAGE;
    }
    return APP_REDRAW_NONE;
}

static app_redraw_t cancel_rename(void) {
    ui_text_input_clear(&s_text_input);
    s_view=FILE_VIEW_ACTIONS;
    return APP_REDRAW_PAGE;
}
static app_redraw_t rename_gesture(app_ctx_t *ctx,const ui_gesture_event_t *ev) {
    ui_input_result_t result=ui_text_input_gesture(&s_text_input,ev);
    if(result==UI_INPUT_CANCEL)return cancel_rename();
    if(result==UI_INPUT_DONE)return save_rename();
    if(result==UI_INPUT_CHANGED){s_editor_notice[0]=0;render_rename(ctx->fb);return APP_REDRAW_AREA;}
    return APP_REDRAW_NONE;
}

static app_redraw_t batch_gesture(const ui_gesture_event_t *ev){
    if(ev->type!=UI_GESTURE_TAP)return APP_REDRAW_NONE;
    ui_action_card_t card=batch_card();
    if((ev->y0<card.top&&ev->y<card.top)||file_tapped(card.close,ev)){
        s_view=FILE_VIEW_LIST;s_batch_delete=false;return APP_REDRAW_PAGE;
    }
    if(file_tapped(ui_nav_action_button(0,2),ev)){
        if(s_batch_delete)s_batch_delete=false;
        else start_move(true);
        return APP_REDRAW_PAGE;
    }
    if(!file_tapped(ui_nav_action_button(1,2),ev))return APP_REDRAW_NONE;
    if(s_batch_delete)return batch_apply(false);
    s_batch_delete=true;
    return APP_REDRAW_PAGE;
}

static app_redraw_t apply_preview_font(font_apply_target_t target){
    const char *path=s_selected.path;
    struct stat st;
    if(!app_font_path_valid(path)){file_notice(UI_MSG("字体文件须位于 fonts 文件夹"));return APP_REDRAW_PAGE;}
    if(!s_font_preview_coverage || stat(path,&st)||!S_ISREG(st.st_mode)||!ttf_font_prepare_preview(path)){
        file_notice(UI_MSG("字体无法加载"));return APP_REDRAW_PAGE;
    }
    esp_err_t err;
    const char *notice;
    bool latin_only=ttf_coverage_latin_only(s_font_preview_coverage);
    switch(target){
    case FONT_APPLY_SYSTEM:
        err=app_font_save_choice(APP_FONT_SYSTEM,ui_i18n_english(),path);
        if(err==ESP_OK)app_font_activate_system();
        notice=UI_MSG("已设为系统字体");
        break;
    case FONT_APPLY_READING:
        err=app_font_save_choice(APP_FONT_READING,latin_only,path);
        notice=latin_only?UI_MSG("已设为英文阅读字体"):UI_MSG("已设为阅读字体");
        break;
    default:
        return APP_REDRAW_NONE;
    }
    (void)app_settings_take_save_error();
    file_notice(err==ESP_OK?notice:UI_MSG("保存失败，请重试"));
    return APP_REDRAW_PAGE;
}
static app_redraw_t font_preview_gesture(const app_ctx_t *ctx,const ui_gesture_event_t *ev){
    bool tap=ev->type==UI_GESTURE_TAP;
    bool short_drag=ev->type==UI_GESTURE_CANCEL&&ctx->released&&!ctx->consumed&&
                    abs((int)ev->x-ev->x0)>abs((int)ev->y-ev->y0);
    if((tap||short_drag||ev->type==UI_GESTURE_SWIPE_L||ev->type==UI_GESTURE_SWIPE_R)&&
       ui_rect_hit(font_slider,ev->x0,ev->y0)){
        int x=ev->x;
        if(x<FONT_PREVIEW_LEFT)x=FONT_PREVIEW_LEFT;
        if(x>FONT_PREVIEW_RIGHT)x=FONT_PREVIEW_RIGHT;
        int span=FONT_PREVIEW_RIGHT-FONT_PREVIEW_LEFT;
        int px=FONT_PREVIEW_MIN+((x-FONT_PREVIEW_LEFT)*(FONT_PREVIEW_MAX-FONT_PREVIEW_MIN)+span/2)/span;
        if(px==s_font_preview_px)return APP_REDRAW_NONE;
        s_font_preview_px=px;
        epd_fill_rect(font_preview_area,UI_GRAY_WHITE,ctx->fb);
        render_font_sample_and_slider(ctx->fb);
        return APP_REDRAW_AREA;
    }
    if(!tap)return APP_REDRAW_NONE;
    if(ui_nav_subpage_close_hit(ev)){s_view=FILE_VIEW_LIST;return APP_REDRAW_PAGE;}
    if(!font_preview_can_apply())return APP_REDRAW_NONE;
    int first_target=ttf_coverage_latin_only(s_font_preview_coverage)?FONT_APPLY_READING:FONT_APPLY_SYSTEM;
    for(int i=first_target;i<FONT_APPLY_COUNT;++i)if(file_tapped(font_apply_rect(i),ev))return apply_preview_font(i);
    return APP_REDRAW_NONE;
}

// 选择器保留设置页归属，不触发文件操作卡片。/ The picker stays in Settings and never opens file action cards.
static EpdRect picker_up_rect(void){
    EpdRect close = ui_nav_subpage_close_rect();
    close.x += close.width;
    return close;
}
static EpdRect picker_button_rect(void){return(EpdRect){142,UI_NAV_TOP-78,400,64};}
static EpdRect reading_cover_off_rect(void){return(EpdRect){466,UI_STATUS_HEIGHT,106,68};}
static bool reading_cover_off_visible(void){
    return s_picker_reading_cover && s_view == FILE_VIEW_LIST && app_settings_reading_cover_path()[0] &&
           s_picker_rotation == app_settings_reading_cover_rotating();
}
static EpdRect picker_preview_rect(void) {
    const int width = 360;
    return (EpdRect){(UI_LOCK_WIDTH - width) / 2, UI_PAGE_Y(194), width,
                     width * UI_LOCK_HEIGHT / UI_LOCK_WIDTH};
}
static EpdRect file_pager_rect(int direction){
    EpdRect r=ui_nav_pager_rect(direction);
    r.y=file_pager_top();
    return r;
}
static bool picker_current(const file_item_t *item){
    if(!s_picker||s_picker_rotation!=(s_picker_reading_cover ? app_settings_reading_cover_rotating() :
                                                                     app_settings_wallpaper_rotating()))return false;
    const char *saved=s_picker_reading_cover?app_settings_reading_cover_path():app_settings_wallpaper_path();
    size_t n=strlen(saved);while(n>7&&saved[n-1]=='/')--n;
    return strlen(item->path)==n&&!strncmp(item->path,saved,n);
}
static void picker_preview_clear(void){free(s_picker_preview);s_picker_preview=NULL;s_picker_preview_ok=s_picker_eligible=false;}
static void picker_preview_open(app_ctx_t *ctx){
    picker_preview_clear();EpdRect r=picker_preview_rect();
    s_picker_preview=heap_caps_malloc((size_t)((r.width+1)/2)*r.height,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    if(s_picker_preview){
        if (s_picker_reading_cover) {
            epd_fill_rect(r,UI_GRAY_WHITE,ctx->fb);
            const char *sample=UI_MSG("清风明月，阅读此刻。");
            for(int y=r.y+96;y<r.y+r.height-48;y+=56)
                ui_text_fixed_vc_gray(ctx->fb,r.x+r.width/2,y,23,sample,EPD_DRAW_ALIGN_CENTER,10,15);
            s_picker_preview_ok=ui_reading_cover_draw(ctx->fb,s_selected.path,r);
        } else s_picker_preview_ok=ui_wallpaper_draw(ctx->fb,s_selected.path,r);
        // 真机缓冲按物理横屏存储，不能按逻辑竖屏行宽直接拷贝。
        // Capture through the rotation-aware bitmap API, never memcpy logical rows from the physical framebuffer.
        if(s_picker_preview_ok)ui_bitmap_capture(ctx->fb,r,s_picker_preview);
    }
    s_picker_eligible=s_picker_preview_ok&&(s_picker_reading_cover||ui_wallpaper_eligible(s_selected.path));
    s_view=FILE_VIEW_WALLPAPER_PREVIEW;
}
static void picker_header(uint8_t *fb){
    const char *title=s_picker_reading_cover?(s_picker_rotation?UI_MSG("书封轮播"):UI_MSG("固定书封")):
        s_picker_rotation?UI_MSG("壁纸轮播"):UI_MSG("固定壁纸");
    bool can_turn_off=reading_cover_off_visible();
    ui_nav_subpage_header(fb,title,ui_text_fit_px(UI_TEXT_HEADING,title,can_turn_off?240:320,60));
    if(can_turn_off){
        EpdRect off=reading_cover_off_rect();
        ui_text_vc(fb,off.x+off.width/2,off.y+off.height/2,UI_TEXT_CAPTION,UI_MSG("关闭"),EPD_DRAW_ALIGN_CENTER,false);
    }
    bool can_up=s_view==FILE_VIEW_WALLPAPER_PREVIEW||strcmp(s_dir,s_picker_reading_cover?PICO_READING_COVERS_PATH:"/sdcard");
    ui_nav_parent(fb,picker_up_rect(),can_up);
}
static void picker_button(uint8_t *fb,const char *label,bool enabled){
    EpdRect r=picker_button_rect();ui_draw_round_rect(fb,r,r.height/2,enabled?UI_GRAY_BLACK:UI_GRAY_ITEM_LINE);
    ui_text_fixed_vc_gray(fb,r.x+r.width/2,r.y+r.height/2,ui_text_fit_px(UI_TEXT_BODY,label,r.width-24,r.height-8),label,EPD_DRAW_ALIGN_CENTER,enabled?0:9,15);
}
static void picker_render_preview(uint8_t *fb){
    ui_clear_page(fb);ui_nav_status(fb);picker_header(fb);EpdRect r=picker_preview_rect();
    if(s_picker_preview_ok)ui_bitmap_draw(fb,r,s_picker_preview);
    else ui_text_vc(fb,342,r.y+r.height/2,UI_TEXT_BODY,UI_MSG("图片无法预览"),EPD_DRAW_ALIGN_CENTER,false);
    char name[128];snprintf(name,sizeof(name),"%s",s_selected.name);fit_name(name,UI_TEXT_CAPTION,600);
    ui_text_vc(fb,342,UI_PAGE_Y(865),UI_TEXT_CAPTION,name,EPD_DRAW_ALIGN_CENTER,false);
    ui_text_vc(fb,342,UI_PAGE_Y(925),UI_TEXT_CAPTION,s_picker_eligible?UI_MSG("轻点图片返回文件夹"):
        s_picker_reading_cover?UI_MSG("请选择带透明区域的 PNG"):UI_MSG("此图片不适合壁纸"),EPD_DRAW_ALIGN_CENTER,false);
    picker_button(fb,s_picker_rotation?UI_MSG("返回文件夹"):UI_MSG("使用此图片"),s_picker_rotation||s_picker_eligible);ui_nav_draw(fb,3);
}
static void picker_parent(void){
    if(s_view==FILE_VIEW_WALLPAPER_PREVIEW){picker_preview_clear();s_view=FILE_VIEW_LIST;return;}
    if(!strcmp(s_dir,s_picker_reading_cover?PICO_READING_COVERS_PATH:"/sdcard"))return;
    char *slash=strrchr(s_dir,'/');if(slash&&slash>s_dir+6)*slash=0;scan_folder(3);
}
static app_redraw_t file_turn(int direction) {
    int next = s_page + direction;
    if (s_folder < 0 || next < 0 || next * visible_rows() >= s_count) return APP_REDRAW_NONE;
    s_page = next;
    return APP_REDRAW_PAGE;
}

static app_redraw_t picker_gesture(app_ctx_t *ctx,const ui_gesture_event_t *ev){
    if(ev->type==UI_GESTURE_LONG_PRESS)return APP_REDRAW_NONE;
    if(ev->type==UI_GESTURE_SWIPE_L||ev->type==UI_GESTURE_SWIPE_U||ev->type==UI_GESTURE_SWIPE_R||ev->type==UI_GESTURE_SWIPE_D){
        if(s_view!=FILE_VIEW_LIST)return APP_REDRAW_NONE;
        return file_turn(ev->type==UI_GESTURE_SWIPE_L||ev->type==UI_GESTURE_SWIPE_U ? 1 : -1);
    }
    if(ev->type!=UI_GESTURE_TAP)return APP_REDRAW_NONE;
    int x=ev->x0,y=ev->y0;
    if(ui_nav_subpage_close_hit(ev)){s_picker_done=true;return APP_REDRAW_PAGE;}
    if(reading_cover_off_visible()&&file_tapped(reading_cover_off_rect(),ev)){
        if(app_settings_save_reading_cover("")!=ESP_OK){
            (void)app_settings_take_save_error();file_notice(UI_MSG("保存失败，请重试"));return APP_REDRAW_PAGE;
        }
        file_notice(UI_MSG("透明书封已关闭"));s_picker_done=true;return APP_REDRAW_PAGE;
    }
    if(file_tapped(picker_up_rect(),ev)){picker_parent();return APP_REDRAW_PAGE;}
    int tab=ui_nav_hit(x,y);if(tab>=0){s_picker_done=true;ui_nav_request(ctx,tab);return APP_REDRAW_NONE;}
    if(s_view==FILE_VIEW_WALLPAPER_PREVIEW){
        if(ui_rect_hit(picker_button_rect(),x,y)){
            if(s_picker_rotation){picker_parent();return APP_REDRAW_PAGE;}
            if(s_picker_reading_cover)picker_preview_open(ctx);
            if(!s_picker_eligible||(!s_picker_reading_cover&&!ui_wallpaper_eligible(s_selected.path))){
                file_notice(s_picker_reading_cover?UI_MSG("请选择带透明区域的 PNG"):UI_MSG("此图片不适合壁纸"));
                return APP_REDRAW_PAGE;
            }
            esp_err_t saved=s_picker_reading_cover?app_settings_save_reading_cover(s_selected.path):
                app_settings_save_wallpaper_path(s_selected.path);
            if(saved!=ESP_OK){(void)app_settings_take_save_error();file_notice(UI_MSG("保存失败，请重试"));return APP_REDRAW_PAGE;}
            file_notice(s_picker_reading_cover?UI_MSG("透明书封已启用"):UI_MSG("已设为息屏壁纸"));s_picker_done=true;return APP_REDRAW_PAGE;
        }
        if(y>=UI_PAGE_Y(194)&&y<UI_NAV_TOP-100){picker_parent();return APP_REDRAW_PAGE;}
        return APP_REDRAW_NONE;
    }
    if(ui_rect_hit(grid_toggle_rect(),x,y)){
        int first=s_page*visible_rows();s_picker_grid=!s_picker_grid;s_page=first/visible_rows();clear_thumbnails();return APP_REDRAW_PAGE;
    }
    if(y<UI_PAGE_Y(202))return APP_REDRAW_NONE;
    if(picker_has_footer_action()&&ui_rect_hit(picker_button_rect(),x,y)){
        if(!s_picker_rotation){
            if(app_settings_save_wallpaper_path("")!=ESP_OK){(void)app_settings_take_save_error();file_notice(UI_MSG("保存失败，请重试"));return APP_REDRAW_PAGE;}
            file_notice(UI_MSG("已使用默认壁纸"));s_picker_done=true;return APP_REDRAW_PAGE;
        }
        if(!wallpaper_rotation_directory_valid(s_dir)){file_notice(UI_MSG("请勿选择根目录"));return APP_REDRAW_PAGE;}
        if(!picker_rotation_selectable()){file_notice(UI_MSG("请选择壁纸目录"));return APP_REDRAW_PAGE;}
        wallpaper_rotation_status_t status = s_picker_reading_cover ? ui_reading_cover_check_subtree(s_dir) :
                                                                       ui_wallpaper_check_subtree(s_dir);
        if(status!=WALLPAPER_ROTATION_OK){
            const char *empty = s_picker_reading_cover ? UI_MSG("无合适书封，请重选") : UI_MSG("无合适壁纸，请重选");
            file_notice(status==WALLPAPER_ROTATION_LIMIT?UI_MSG("目录过大，请选择子目录"):status==WALLPAPER_ROTATION_IO?UI_MSG("文件夹读取失败"):status==WALLPAPER_ROTATION_MEMORY?UI_MSG("内存不足，请重试"):empty);
            return APP_REDRAW_PAGE;
        }
        esp_err_t saved = s_picker_reading_cover ? app_settings_set_reading_cover_directory(s_dir) :
                                                   app_settings_set_wallpaper_directory(s_dir);
        if(saved!=ESP_OK){(void)app_settings_take_save_error();file_notice(UI_MSG("保存失败，请重试"));return APP_REDRAW_PAGE;}
        file_notice(s_picker_reading_cover ? UI_MSG("已启用书封轮播") : UI_MSG("已启用壁纸轮播"));
        s_picker_done=true;return APP_REDRAW_PAGE;
    }
    if(s_count>visible_rows())for(int direction=-1;direction<=1;direction+=2)if(ui_rect_hit(file_pager_rect(direction),x,y)){
        return file_turn(direction);
    }
    int row=(y-UI_PAGE_Y(214))/file_row_height();bool inside=x>=36&&x<648&&y>=UI_PAGE_Y(214)&&y<file_pager_top();
    if(grid_active()){EpdRect cell=grid_cell(0);inside=inside&&y<cell.y+cell.height*grid_rows();row=inside?(y-cell.y)/cell.height*grid_columns()+(x-36)/cell.width:-1;}
    int index=s_page*visible_rows()+row;
    if(inside&&row>=0&&row<visible_rows()&&index<s_count){
        s_selected=s_files[index];
        if(s_selected.is_dir){snprintf(s_dir,sizeof(s_dir),"%s",s_selected.path);scan_folder(3);}
        else picker_preview_open(ctx);
        return APP_REDRAW_PAGE;
    }
    return APP_REDRAW_NONE;
}

static app_redraw_t open_file_actions(const file_item_t *item){
    s_selected=*item;
    probe_wallpaper_action();
    s_view=FILE_VIEW_ACTIONS;
    s_confirm=FILE_CONFIRM_NONE;
    s_message[0]=0;
    return APP_REDRAW_PAGE;
}

static app_redraw_t apps_turn(int direction) {
    int next = s_apps_page + direction;
    if (next < 0 || next >= apps_page_count()) return APP_REDRAW_NONE;
    s_apps_page = next;
    return APP_REDRAW_PAGE;
}

static void open_storage_overview(void) {
    s_view = FILE_VIEW_OVERVIEW;
    s_folder = -1;
    s_count = 0;
    s_storage_entry[0] = 0;
    strlcpy(s_dir,"/sdcard",sizeof(s_dir));
    clear_thumbnails();
    s_scan_pending = read_pico_sd_get_info(&s_sd) == ESP_ERR_NOT_FINISHED;
    storage_check_revisions();
    for (unsigned i = 0; i < STORAGE_CATEGORY_COUNT; ++i)
        if ((s_storage.valid & (1u << i)) && s_storage.usage[i].incomplete) storage_dirty(1u << i);
    if (!s_storage.total) s_storage.space_pending = true;
}

static app_redraw_t storage_gesture(app_ctx_t *ctx, const ui_gesture_event_t *ev) {
    if (ev->type != UI_GESTURE_TAP) return APP_REDRAW_NONE;
    if (ui_nav_subpage_close_hit(ev)) {
        storage_close_walk();
        s_view = FILE_VIEW_LIST;
        return APP_REDRAW_PAGE;
    }
    int tab = ui_nav_hit(ev->x0,ev->y0);
    if (tab >= 0) {
        if (ui_nav_hit(ev->x,ev->y) == tab) ui_nav_request(ctx,tab);
        return APP_REDRAW_NONE;
    }
    if (!s_sd.mounted) return APP_REDRAW_NONE;
    for (unsigned i = 0; i <= STORAGE_CATEGORY_COUNT; ++i) {
        if (!file_tapped(storage_row(i),ev)) continue;
        storage_close_walk();
        const char *path = i == STORAGE_CATEGORY_COUNT ? "/sdcard" : storage_root(i);
        strlcpy(s_storage_entry,path,sizeof(s_storage_entry));
        strlcpy(s_dir,s_storage_entry,sizeof(s_dir));
        s_view = FILE_VIEW_LIST;
        s_folder = 3;
        scan_folder(s_folder);
        return APP_REDRAW_PAGE;
    }
    return APP_REDRAW_NONE;
}

static app_redraw_t apps_open(app_ctx_t *ctx, app_tile_t app) {
    extern const app_desc_t app_transfer, app_cloud, app_pindou, app_dictionary, app_onedrive, app_book;
    switch (app) {
    case APP_TILE_STORAGE:
        open_storage_overview();
        return APP_REDRAW_PAGE;
    case APP_TILE_TRANSFER:
        app_transfer_request_method_picker();
        ctx->request_app = &app_transfer;
        break;
    case APP_TILE_CLOUD:
        ctx->request_app = &app_cloud;
        break;
    case APP_TILE_EXCERPTS:
        app_book_request_excerpts();
        ctx->request_app = &app_book;
        break;
    case APP_TILE_ONEDRIVE:
        ctx->request_app = &app_onedrive;
        break;
    case APP_TILE_BEADS:
        ctx->request_app = &app_pindou;
        break;
    case APP_TILE_DICTIONARY:
        ctx->request_app = &app_dictionary;
        break;
#ifdef IFINK_INKBUDDY
    case APP_TILE_TERMINAL:
        ctx->request_app = &app_inkbuddy;
        break;
#endif
    default:
        break;
    }
    return APP_REDRAW_NONE;
}

static app_redraw_t apps_move_slot(int target) {
    if (target < 0) return APP_REDRAW_NONE;
    uint8_t next[APPS_SLOT_COUNT];
    memcpy(next, s_apps_slots, sizeof(next));
    uint8_t selected = next[s_apps_edit_slot];
    next[s_apps_edit_slot] = next[target];
    next[target] = selected;
    apps_compact_pages(next);
    if (settings_storage_put_blob("read_pico", apps_layout_key, next, sizeof(next)) != ESP_OK) {
        file_notice(UI_MSG("设置保存失败，请重试"));
        return APP_REDRAW_PAGE;
    }
    memcpy(s_apps_slots, next, sizeof(s_apps_slots));
    s_apps_edit_slot = (int)((uint8_t *)memchr(next, selected, sizeof(next)) - next);
    s_apps_page = s_apps_edit_slot / APPS_PER_PAGE;
    return APP_REDRAW_PAGE;
}

static app_redraw_t apps_gesture(app_ctx_t *ctx, const ui_gesture_event_t *ev) {
    if (s_apps_edit_slot >= 0) {
        if (ev->type != UI_GESTURE_TAP) return APP_REDRAW_NONE;
        ui_action_card_t card = apps_move_card();
        if (file_tapped(card.close, ev) || (ev->y0 < card.top && ev->y < card.top)) {
            s_apps_edit_slot = -1;
            return APP_REDRAW_PAGE;
        }
        for (apps_move_t move = APPS_MOVE_PREVIOUS; move < APPS_MOVE_COUNT; ++move)
            if (file_tapped(apps_move_button(move), ev))
                return apps_move_slot(apps_move_target(s_apps_edit_slot, move));
        return APP_REDRAW_NONE;
    }
    if (ev->type == UI_GESTURE_LONG_PRESS) {
        const int first = s_apps_page * APPS_PER_PAGE;
        for (int slot = 0; slot < APPS_PER_PAGE; ++slot) {
            if (!s_apps_slots[first + slot] || !file_tapped(apps_cell(slot), ev)) continue;
            s_apps_edit_slot = first + slot;
            return APP_REDRAW_PAGE;
        }
        return APP_REDRAW_NONE;
    }
    if (ev->type == UI_GESTURE_SWIPE_L || ev->type == UI_GESTURE_SWIPE_R) {
        EpdRect grid = {0,APPS_GRID_TOP,UI_LOCK_WIDTH,APPS_GRID_HEIGHT};
        return ui_rect_hit(grid,ev->x0,ev->y0) ? apps_turn(ev->type == UI_GESTURE_SWIPE_L ? 1 : -1) : APP_REDRAW_NONE;
    }
    if (ev->type != UI_GESTURE_TAP) return APP_REDRAW_NONE;
    int tab = ui_nav_hit(ev->x0,ev->y0);
    if (tab >= 0) {
        if (ui_nav_hit(ev->x,ev->y) == tab) ui_nav_request(ctx,tab);
        return APP_REDRAW_NONE;
    }
    for (int direction = -1; direction <= 1; direction += 2)
        if (file_tapped(ui_nav_page_arrow_rect(direction,APPS_PAGER_Y),ev))
            return apps_turn(direction);
    int first = s_apps_page * APPS_PER_PAGE;
    for (int slot = 0; slot < APPS_PER_PAGE; ++slot)
        if (s_apps_slots[first + slot] && file_tapped(apps_cell(slot), ev))
            return apps_open(ctx, s_apps_slots[first + slot]);
    return APP_REDRAW_NONE;
}

static app_redraw_t on_gesture(app_ctx_t *ctx, const ui_gesture_event_t *ev) {
    s_now_ms=ctx->now_ms;
    if (s_view == FILE_VIEW_ACTIONS) return action_gesture(ctx, ev);
    if (s_view == FILE_VIEW_BATCH) return batch_gesture(ev);
    if (s_view == FILE_VIEW_RENAME) return rename_gesture(ctx,ev);
    if (s_view == FILE_VIEW_FONT_PREVIEW) return font_preview_gesture(ctx,ev);
    if (s_view == FILE_VIEW_OVERVIEW) return storage_gesture(ctx,ev);
    if (s_folder < 0 && s_view == FILE_VIEW_LIST) return apps_gesture(ctx,ev);
    if(ev->type==UI_GESTURE_TAP&&grid_available()&&ui_rect_hit(grid_toggle_rect(),ev->x0,ev->y0)){
        int first=s_page*visible_rows(),tree=image_tree(folder_root(s_folder));s_grid_modes[tree]=!s_grid_modes[tree];s_page=first/visible_rows();clear_thumbnails();return APP_REDRAW_PAGE;
    }
    if(ev->type==UI_GESTURE_TAP && (s_view==FILE_VIEW_LIST||s_view==FILE_VIEW_MOVE)) {
        int rows=visible_rows();
        if(s_folder>=0 && s_count>rows)for(int direction=-1;direction<=1;direction+=2)if(ui_rect_hit(ui_nav_pager_rect(direction),ev->x0,ev->y0)){
            return file_turn(direction);
        }
    }
    if (s_view == FILE_VIEW_MOVE) {
        if (ev->type == UI_GESTURE_SWIPE_L || ev->type == UI_GESTURE_SWIPE_R)
            return file_turn(ev->type == UI_GESTURE_SWIPE_L ? 1 : -1);
        if (ev->type != UI_GESTURE_TAP) return APP_REDRAW_NONE;
        if (ui_nav_subpage_close_hit(ev)) {
            if (strcmp(s_dir, move_root())) {
                char *slash = strrchr(s_dir, '/'); if (slash) *slash = 0;
                scan_folder(3);
            } else leave_move(false);
            return APP_REDRAW_PAGE;
        }
        if(file_tapped((EpdRect){355,UI_PAGE_Y(875),293,76},ev))
            return s_batch_move?batch_apply(true):move_selected();
        if(file_tapped((EpdRect){36,UI_PAGE_Y(875),293,76},ev)){
            leave_move(false);
            return APP_REDRAW_PAGE;
        }
        int row = (ev->y0 - UI_PAGE_Y(214)) / file_row_height();
        int index = s_page * visible_rows() + row;
        if (ev->y0 >= UI_PAGE_Y(214) && row >= 0 && row < visible_rows() && index < s_count) {
            copy_utf8(s_dir, sizeof(s_dir), s_files[index].path);
            scan_folder(3);
            return APP_REDRAW_PAGE;
        }
        return APP_REDRAW_NONE;
    }
    if (ev->type == UI_GESTURE_SWIPE_L || ev->type == UI_GESTURE_SWIPE_R)
        return file_turn(ev->type == UI_GESTURE_SWIPE_L ? 1 : -1);
    if (ev->type != UI_GESTURE_TAP && ev->type != UI_GESTURE_LONG_PRESS) return APP_REDRAW_NONE;
    bool long_press = ev->type == UI_GESTURE_LONG_PRESS;
    if (long_press && (s_folder < 0 || ev->y0 < UI_PAGE_Y(214))) return APP_REDRAW_NONE;
    int tab = ui_nav_hit(ev->x0, ev->y0);
    if (!long_press && tab >= 0) { ui_nav_request(ctx, tab); return APP_REDRAW_NONE; }
    if (s_folder >= 0) {
        if (!long_press && ui_nav_subpage_close_hit(ev)) {
            batch_reset();
            if (s_storage_entry[0] && !strcmp(s_dir,s_storage_entry)) {
                open_storage_overview();
            } else if (s_folder == 3 && strcmp(s_dir, "/sdcard")) {
                char *slash = strrchr(s_dir, '/'); if (slash) *slash = 0;
                scan_folder(3);
            } else s_folder = -1;
            return APP_REDRAW_PAGE;
        }
        if(!long_press&&batch_kind()&&file_tapped(batch_button_rect(),ev)){
            if(!s_batch_count)return APP_REDRAW_NONE;
            if(s_batch_count==1)return open_file_actions(&s_batch_items[0]);
            s_batch_delete=false;s_view=FILE_VIEW_BATCH;return APP_REDRAW_PAGE;
        }
        int row = (int)(ev->y0 - UI_PAGE_Y(214)) / file_row_height();
        bool inside=ev->y0>=UI_PAGE_Y(214);
        if(grid_active()){
            EpdRect cell=grid_cell(0);inside=ev->x0>=36&&ev->x0<648&&ev->y0>=cell.y&&ev->y0<cell.y+cell.height*grid_rows();
            row=inside?((int)ev->y0-cell.y)/cell.height*grid_columns()+((int)ev->x0-36)/cell.width:-1;
        }
        int index = s_page * visible_rows() + row;
        if (inside && row >= 0 && row < visible_rows() && index < s_count) {
            if (long_press) return open_file_actions(&s_files[index]);
            if (s_folder == 3 && s_files[index].is_dir) {
                if (strlen(s_files[index].path) >= sizeof(s_dir)) {
                    file_notice(UI_MSG("目录路径过长")); return APP_REDRAW_PAGE;
                }
                batch_reset();
                ui_snprintf(s_dir, sizeof(s_dir), "%s", s_files[index].path);
                scan_folder(3);
                return APP_REDRAW_PAGE;
            }
            if(batch_eligible(&s_files[index],batch_kind())){
                EpdRect bounds={36,UI_PAGE_Y(214)+row*file_row_height(),612,file_row_height()};
                if(!file_tapped(bounds,ev))return APP_REDRAW_NONE;
                batch_toggle(&s_files[index]);
                return APP_REDRAW_PAGE;
            }
            s_selected = s_files[index];
            open_selected(ctx);
            return ctx->request_app ? APP_REDRAW_NONE : APP_REDRAW_PAGE;
        }
        return APP_REDRAW_NONE;
    }
    return APP_REDRAW_NONE;
}

static app_redraw_t on_key(app_ctx_t *ctx, int key) {
    if (s_apps_edit_slot >= 0) {
        if (key != UI_KEY_2) return APP_REDRAW_NONE;
        s_apps_edit_slot = -1;
        return APP_REDRAW_PAGE;
    }
    if (key != UI_KEY_2) {
        int direction = key == UI_KEY_1 ? -1 : 1;
        if (s_view == FILE_VIEW_LIST && s_folder < 0) return apps_turn(direction);
        if (s_view == FILE_VIEW_LIST || s_view == FILE_VIEW_MOVE) return file_turn(direction);
        return APP_REDRAW_NONE;
    }
    if (s_view == FILE_VIEW_LIST && s_folder < 0) {
        ui_nav_request(ctx, 0);
        return APP_REDRAW_NONE;
    }
    if (s_view == FILE_VIEW_RENAME) return cancel_rename();
    EpdRect target = ui_nav_subpage_close_rect();
    if (s_view == FILE_VIEW_ACTIONS)
        target = s_confirm ? ui_nav_action_button(0,2) : file_card().close;
    else if (s_view == FILE_VIEW_BATCH)
        target = s_batch_delete ? ui_nav_action_button(0,2) : batch_card().close;
    ui_gesture_event_t tap = ui_tap_at(target.x + target.width / 2, target.y + target.height / 2);
    return on_gesture(ctx, &tap);
}
static EpdRect file_area_hint(app_ctx_t *ctx){(void)ctx;return s_status_area;}
static bool files_present(app_ctx_t *ctx,app_redraw_t redraw){
    if(redraw==APP_REDRAW_AREA&&s_status_area.height){
        guard_draw_result(ctx->hl,update_display_area_diff_with(ctx->hl,&E0470_WAVEFORM,MODE_GL16,s_status_area));
        s_status_area=(EpdRect){0};return true;
    }
    if(redraw==APP_REDRAW_AREA&&s_view==FILE_VIEW_FONT_PREVIEW){
        guard_draw_result(ctx->hl,update_display_area_diff_with(ctx->hl,&E0470_WAVEFORM,MODE_GL16,font_preview_area));
        return true;
    }
    // 全页呈现可能由唤醒恢复从AREA提升，必须消费原来的局部刷新标记。
    // A wake recovery can promote AREA to a page/full present; consume the old region token.
    if(redraw==APP_REDRAW_PAGE||redraw==APP_REDRAW_FULL){s_status_area=(EpdRect){0};prepare_thumbnails();}
    if(redraw==APP_REDRAW_PAGE && s_view!=FILE_VIEW_RENAME && s_view!=FILE_VIEW_FONT_PREVIEW){
        render(ctx,ctx->fb);
        SHELF_PERF_SCOPE(nav_output_perf,SP_NAV_OUTPUT,2,redraw);
        guard_draw_result(ctx->hl,s_view == FILE_VIEW_LIST && s_folder < 0 ?
            update_display_root_page(ctx->hl,(EpdRect){0},ui_nav_rect()) :
            update_display_navigation_page(ctx->hl,(EpdRect){0},ui_nav_rect()));
        return true;
    }
    if(redraw!=APP_REDRAW_AREA||s_view!=FILE_VIEW_RENAME)return false;
    guard_draw_result(ctx->hl,update_display_area_diff_with(ctx->hl,&E0470_WAVEFORM,MODE_GL16,ui_text_input_area()));
    return true;
}
static void files_on_exit(app_ctx_t *ctx){(void)ctx;storage_close_walk();clear_thumbnails();batch_reset();ui_nav_notice_clear();s_status_area=(EpdRect){0};}
static bool no_menu_handle(app_ctx_t *ctx) { (void)ctx; return false; }

const app_desc_t app_files = {
    .title = UI_MSG("应用"), .detail = UI_MSG("传输、存储卡与数字拼豆"), .enter_full = false,
    .owns_keys = true, .menu_handle_enabled = no_menu_handle,
    .on_enter = on_enter, .on_exit=files_on_exit, .on_media_lost = on_media_lost, .on_media_ready = on_media_ready,
    .render = render, .on_tick = on_tick, .present = files_present, .area_hint=file_area_hint,
    .on_gesture = on_gesture, .on_key = on_key, .defer_middle_short = true,
};

void app_files_wallpaper_open(app_ctx_t *ctx,wallpaper_picker_t mode){
    clear_thumbnails();picker_preview_clear();s_picker=true;
    s_picker_rotation=mode==WALLPAPER_PICK_ROTATION||mode==WALLPAPER_PICK_READING_ROTATION;
    s_picker_reading_cover=mode>=WALLPAPER_PICK_READING_COVER;s_picker_done=false;s_now_ms=ctx->now_ms;
    s_folder=3;s_page=0;s_view=FILE_VIEW_LIST;s_scan_pending=false;s_confirm=FILE_CONFIRM_NONE;s_message[0]=0;
    struct stat st;
    const char *path=s_picker_reading_cover?PICO_READING_COVERS_PATH:
        !stat(PICO_WALLPAPER_PATH,&st)&&S_ISDIR(st.st_mode)?PICO_WALLPAPER_PATH:PICO_PICTURES_PATH;
    snprintf(s_dir,sizeof(s_dir),"%s",path);scan_folder(3);prepare_thumbnails();
}
void app_files_wallpaper_close(void){clear_thumbnails();picker_preview_clear();s_picker=false;s_picker_done=false;s_scan_pending=false;s_status_area=(EpdRect){0};}
void app_files_wallpaper_render(app_ctx_t *ctx,uint8_t *fb){render(ctx,fb);}
app_redraw_t app_files_wallpaper_gesture(app_ctx_t *ctx,const ui_gesture_event_t *event){s_now_ms=ctx->now_ms;app_redraw_t r=picker_gesture(ctx,event);if(!s_picker_done)prepare_thumbnails();return r;}
app_redraw_t app_files_wallpaper_key(app_ctx_t *ctx,int key){
    s_now_ms = ctx->now_ms;
    if (key != UI_KEY_2) {
        if (s_view != FILE_VIEW_LIST) return APP_REDRAW_NONE;
        app_redraw_t redraw = file_turn(key == UI_KEY_1 ? -1 : 1);
        if (redraw != APP_REDRAW_NONE) prepare_thumbnails();
        return redraw;
    }
    // 壁纸入口和卡根退出，其余目录使用上一级。/ Exit from the wallpaper entry or card root; other folders go up.
    bool exit = s_view == FILE_VIEW_LIST && (s_picker_reading_cover?
        !strcmp(s_dir,PICO_READING_COVERS_PATH):
        (!strcmp(s_dir,PICO_WALLPAPER_PATH)||!strcmp(s_dir,PICO_PICTURES_PATH)||!strcmp(s_dir,"/sdcard")));
    EpdRect target = exit ? ui_nav_subpage_close_rect() : picker_up_rect();
    ui_gesture_event_t tap = ui_tap_at(target.x + target.width / 2, target.y + target.height / 2);
    return app_files_wallpaper_gesture(ctx,&tap);
}
app_redraw_t app_files_wallpaper_tick(app_ctx_t *ctx){app_redraw_t r=on_tick(ctx);if(r==APP_REDRAW_PAGE)prepare_thumbnails();if(r==APP_REDRAW_AREA)s_status_area=(EpdRect){0};return r;}
bool app_files_wallpaper_finished(void){return s_picker_done;}

void app_files_wallpaper_media_changed(app_ctx_t *ctx,bool ready){
    (void)ctx;clear_thumbnails();picker_preview_clear();s_view=FILE_VIEW_LIST;s_count=0;
    read_pico_sd_get_info(&s_sd);s_scan_pending=ready;if(!ready)file_notice(UI_MSG("TF 卡尚未挂载"));
}
