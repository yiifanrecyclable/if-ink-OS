/* SPDX-License-Identifier: Apache-2.0
 * 中文：坚果云目录多选和下载进度页，纯绘制读取一致会话快照。
 * English: Nutstore multi-selection and download progress, painted only from session snapshots.
 */
#include "app_cloud.h"
#include "app.h"
#include "app_registry.h"
#include "cloud_sync.h"
#include "onedrive.h"
#include "read_pico_transfer.h"
#include "ui_gesture.h"
#include "ui_kit.h"
#include "ui_nav.h"
#include "ui_menu.h"
#include "display.h"
#include "settings.h"
#include "e0470_epaper_waveform.h"
#include <stdio.h>
#include <string.h>
#include <time.h>
static bool s_cloud_onedrive, s_cloud_folder_picker;
static cloud_folder_picker_t s_folder_picker;
static unsigned s_cloud_page, s_cloud_seen;
static int64_t s_cloud_last_draw;
static cloud_status_t s_cloud_drawn;
static int cloud_row_height(void) { return ui_list_row_height(true); }
static unsigned cloud_rows(void) { return (unsigned)ui_list_visible_rows(UI_PAGE_Y(244),948,cloud_row_height()); }
enum { CLOUD_ACTION_TOP = UI_NAV_PAGER_TOP - 86, CLOUD_ACTION_HEIGHT = 64 };
static const EpdRect cloud_sync_selected_rect = {36, CLOUD_ACTION_TOP, 298, CLOUD_ACTION_HEIGHT};
static const EpdRect cloud_refresh_rect = {342, CLOUD_ACTION_TOP, 149, CLOUD_ACTION_HEIGHT};
static const EpdRect cloud_switch_folder_rect = {499, CLOUD_ACTION_TOP, 149, CLOUD_ACTION_HEIGHT};
static const EpdRect cloud_folder_cancel_rect = {36, CLOUD_ACTION_TOP, 200, CLOUD_ACTION_HEIGHT};
static const EpdRect cloud_folder_confirm_rect = {242, CLOUD_ACTION_TOP, 406, CLOUD_ACTION_HEIGHT};
static const EpdRect cloud_parent_rect = {496, UI_PAGE_Y(171), 152, 62};
static const EpdRect cloud_progress_area = {36, UI_PAGE_Y(513), 612, 74};
static const EpdRect cloud_progress_track = {60, UI_PAGE_Y(513), 564, 12};

static int cloud_progress_width(const cloud_status_t *status) {
    if (!status->bytes_total) return 0;
    const int width = cloud_progress_track.width;
    return status->bytes_done >= status->bytes_total ? width :
        (int)(status->bytes_done * width / status->bytes_total);
}

static void cloud_draw_progress(uint8_t *fb, const cloud_status_t *status) {
    epd_fill_rect(cloud_progress_area, UI_GRAY_WHITE, fb);
    EpdRect track = cloud_progress_track;
    epd_fill_rect(track, 0xc0, fb);
    track.width = cloud_progress_width(status);
    if (track.width) epd_fill_rect(track, 0x40, fb);
    if (status->bytes_total) {
        char count[64];
        ui_snprintf(count, sizeof(count), "%llu / %llu KB", (unsigned long long)(status->bytes_done / 1024),
                     (unsigned long long)(status->bytes_total / 1024));
        ui_text_vc(fb, cloud_progress_track.x + cloud_progress_track.width, UI_PAGE_Y(558), 20,
                   count, EPD_DRAW_ALIGN_RIGHT, false);
    }
}

static bool cloud_progress_only(const cloud_status_t *status) {
    const cloud_status_t *before = &s_cloud_drawn;
    return !s_cloud_folder_picker && status->busy && before->busy && status->total &&
        status->total == before->total && status->done == before->done &&
        status->cancel_requested == before->cancel_requested &&
        status->listing_ready == before->listing_ready && status->listing_partial == before->listing_partial &&
        status->count == before->count && status->listing_total == before->listing_total &&
        status->configured == before->configured && !strcmp(status->folder, before->folder) &&
        !strcmp(status->indicator, before->indicator) && !strcmp(status->message, before->message);
}

static bool cloud_progress_changed(const cloud_status_t *status) {
    return cloud_progress_width(status) != cloud_progress_width(&s_cloud_drawn) ||
        (status->bytes_total != 0) != (s_cloud_drawn.bytes_total != 0) ||
        status->bytes_total / 1024 != s_cloud_drawn.bytes_total / 1024 ||
        (status->bytes_total && status->bytes_done / 1024 != s_cloud_drawn.bytes_done / 1024);
}

static int cloud_pages(unsigned count) {
    return count ? 1 + (int)((count - 1) / cloud_rows()) : 1;
}

static void cloud_fit(char *text, int px, int width) {
    while (*text && ui_text_fixed_width_px(ui_text_effective_px(px), text) > width) {
        size_t n = strlen(text) - 1;
        while (n && ((unsigned char)text[n] & 0xc0) == 0x80)
            --n;
        text[n] = 0;
    }
}
void cloud_folder_picker_draw(const cloud_folder_picker_t *picker, uint8_t *fb) {
    cloud_status_t status;
    cloud_get_status(&status);
    char path[sizeof(picker->path)];
    const char *root = picker->service == CLOUD_ONEDRIVE ? UI_MSG("OneDrive 根目录") : UI_MSG("坚果云根目录");
    const char *label = picker->path[0] ? picker->path : ui_message(root);
    ui_snprintf(path, sizeof(path), "%s", label);
    cloud_fit(path, UI_TEXT_CAPTION, 440);
    ui_text_vc(fb, 36, UI_PAGE_Y(203), UI_TEXT_CAPTION, path, EPD_DRAW_ALIGN_LEFT, false);
    if (picker->path[0] && !status.busy)
        ui_draw_button(fb, cloud_parent_rect, UI_MSG("上一级"), false);
    ui_draw_button(fb, cloud_folder_cancel_rect, UI_MSG("取消"), false);
    bool ready = picker->requested && status.folders_ready;
    if (status.busy || !ready || !status.count) {
        const char *detail = status.busy || !ready ? status.message : UI_MSG("没有子文件夹");
        if (!detail[0]) detail = UI_MSG("读取失败，请重试");
        int px = ui_text_fit_px(UI_TEXT_BODY, detail, 612, 52);
        ui_text_fixed_vc(fb, 342, UI_PAGE_Y(390), px, detail, EPD_DRAW_ALIGN_CENTER, false);
    }
    if (status.busy) return;
    if (!ready) {
        ui_draw_button(fb, cloud_folder_confirm_rect, UI_MSG("重试"), false);
        return;
    }
    for (unsigned row = 0; row < cloud_rows(); ++row) {
        cloud_entry_t entry;
        if (!cloud_get_entry(picker->page * cloud_rows() + row, &entry)) break;
        const int y = UI_PAGE_Y(244) + row * cloud_row_height();
        const int center = y + cloud_row_height() / 2;
        ui_draw_icon(fb, 63, center, 32, UI_ICON_FOLDER, UI_GRAY_BLACK);
        cloud_fit(entry.name, UI_TEXT_BODY, 480);
        ui_text_vc(fb, 93, center, UI_TEXT_BODY, entry.name, EPD_DRAW_ALIGN_LEFT, false);
        ui_draw_icon(fb, 610, center, 28, UI_ICON_CHEVRON_RIGHT, 0x60);
        ui_hairline(fb, y + cloud_row_height() - 2, 44, 596, 0xc0);
    }
    if (picker->path[0] || picker->service == CLOUD_ONEDRIVE)
        ui_draw_button(fb, cloud_folder_confirm_rect, UI_MSG("使用此文件夹"), true);
    int pages = cloud_pages(status.count);
    ui_nav_draw_pager(fb, status.count, UI_MSG("个文件夹"), (int)picker->page < pages ? picker->page : 0, pages);
}

static void render(app_ctx_t *ctx, uint8_t *fb) {
    (void)ctx;
    cloud_status_t status;
    cloud_get_status(&status);
    s_cloud_drawn = status;
    ui_clear_page(fb);
    ui_nav_status(fb);
    ui_nav_subpage_header(fb, s_cloud_onedrive ? "OneDrive" : UI_MSG("坚果云同步"), ui_text_effective_px(34));
    if (s_cloud_folder_picker) {
        cloud_folder_picker_draw(&s_folder_picker, fb);
        ui_nav_draw(fb, 2);
        return;
    }
    char folder[241];
    ui_snprintf(folder, sizeof(folder), "%s", status.folder[0] ? status.folder : s_cloud_onedrive ? "/" : CLOUD_DEFAULT_FOLDER);
    cloud_fit(folder, 22, 190);
    ui_text_vc(fb, 36,UI_PAGE_Y(203), 22, folder, EPD_DRAW_ALIGN_LEFT, false);
    char info[96];
    if (!s_cloud_onedrive && status.listing_ready) {
        const char *summary = status.listing_partial ? UI_MSG("已读取%u项，已列出最新%u项")
                                                     : UI_MSG("文件总数%u项，已列出最新%u项");
        ui_snprintf(info, sizeof(info), ui_message(summary), status.listing_total, status.count);
        const char *warning = NULL;
        if (status.listing_total > 700)
            warning = UI_MSG("总数已超上限，请尽快清理");
        else if (status.listing_total > 600)
            warning = UI_MSG("总数接近上限，请及时清理");
        int y = warning ? UI_PAGE_Y(184) : UI_PAGE_Y(203);
        int px = ui_text_fit_px(UI_TEXT_CAPTION, info, 400, 30);
        ui_text_fixed_vc(fb, 648, y, px, info, EPD_DRAW_ALIGN_RIGHT, false);
        if (warning) {
            px = ui_text_fit_px(UI_TEXT_CAPTION, warning, 400, 26);
            ui_text_fixed_vc(fb, 648, UI_PAGE_Y(220), px, warning, EPD_DRAW_ALIGN_RIGHT, false);
        }
    } else {
        ui_snprintf(info, sizeof(info), "%s", status.indicator[0] ? status.indicator
                    : status.configured ? UI_MSG("待读取目录") : UI_MSG("未配置账号"));
        cloud_fit(info, 18, 400);
        ui_text_vc(fb, 648, UI_PAGE_Y(203), 18, info, EPD_DRAW_ALIGN_RIGHT, false);
    }
    if (status.busy) {
        char text[160];
        ui_snprintf(text, sizeof(text), "%s", status.message);
        cloud_fit(text, 25, 572);
        ui_text_vc(fb, 342,UI_PAGE_Y(390), 25, text, EPD_DRAW_ALIGN_CENTER, false);
        char count[64];
        if (status.total)
            ui_snprintf(count, sizeof(count), UI_MSG("已入库 %u / %u"), status.done, status.total);
        else
            ui_snprintf(count, sizeof(count), UI_MSG("读取完成后可勾选下载"));
        ui_text_vc(fb, 342,UI_PAGE_Y(454), 22, count, EPD_DRAW_ALIGN_CENTER, false);
        if (status.total) cloud_draw_progress(fb, &status);
        EpdRect cancel = {36, CLOUD_ACTION_TOP, 612, CLOUD_ACTION_HEIGHT};
        ui_draw_button(fb, cancel, status.cancel_requested ? UI_MSG("正在停止…") : UI_MSG("取消同步"), false);
    } else {
        if (!status.count) {
            char text[160];
            ui_snprintf(text, sizeof(text), "%s", status.message[0] ? status.message : UI_MSG("目录中还没有可读内容"));
            cloud_fit(text, 23, 572);
            ui_text_vc(fb, 342,UI_PAGE_Y(378), 23, text, EPD_DRAW_ALIGN_CENTER, false);
            if (!status.configured) {
                if (!s_cloud_onedrive) ui_text_vc(fb, 342,UI_PAGE_Y(432), 21, UI_MSG("前往 设置 → 坚果云"), EPD_DRAW_ALIGN_CENTER, false);
                ui_draw_button(fb, (EpdRect){36,UI_PAGE_Y(505), 612, 78}, s_cloud_onedrive ? UI_MSG("打开 OneDrive 设置") : UI_MSG("打开坚果云设置"), false);
            }
        }
        unsigned selected = 0;
        for (unsigned i = 0; i < status.count; ++i) {
            cloud_entry_t entry;
            if (cloud_get_entry(i, &entry) && entry.selected)
                ++selected;
        }
        for (unsigned row = 0; row < cloud_rows(); ++row) {
            unsigned i = s_cloud_page * cloud_rows() + row;
            cloud_entry_t entry;
            if (!cloud_get_entry(i, &entry))
                break;
            int y = UI_PAGE_Y(244) + row * cloud_row_height();
            char name[241];
            ui_snprintf(name, sizeof(name), "%s", entry.name);
            cloud_fit(name, 23, 510);
            ui_text_vc(fb, 44, y+12+ui_text_line_height(UI_TEXT_BODY)/2, UI_TEXT_BODY, name, EPD_DRAW_ALIGN_LEFT, false);
            char detail[120];
            if (entry.error[0])
                ui_snprintf(detail, sizeof(detail), "%s", entry.error);
            else if (entry.date_ms) {
                time_t t = entry.date_ms / 1000;
                struct tm date;
                char day[16] = "";
                if (app_zone_localtime(app_settings_time_zone(), t, &date))
                    strftime(day, sizeof(day), "%Y-%m-%d", &date);
                ui_snprintf(detail, sizeof(detail), "%s · %llu KB", day, (unsigned long long)(entry.bytes / 1024));
            } else
                ui_snprintf(detail, sizeof(detail), UI_MSG("日期未知 · %llu KB"),
                         (unsigned long long)(entry.bytes / 1024));
            cloud_fit(detail, 18, 510);
            ui_text_fixed_vc(fb, 44, y+12+ui_text_line_height(UI_TEXT_BODY)+ui_text_line_height(UI_TEXT_CAPTION)/2, ui_text_effective_px(UI_TEXT_CAPTION), detail, EPD_DRAW_ALIGN_LEFT, false);
            EpdRect box = {590, y+(cloud_row_height()-34)/2, 34, 34};
            ui_draw_round_rect(fb, box, 7, entry.selectable ? 0x70 : 0xc0);
            if (entry.selected) {
                ui_fill_round_rect(fb, box, 7, UI_GRAY_BLACK);
                epd_draw_line(598, y+cloud_row_height()/2, 605, y+cloud_row_height()/2+6, UI_GRAY_WHITE, fb);
                epd_draw_line(605, y+cloud_row_height()/2+6, 618, y+cloud_row_height()/2-9, UI_GRAY_WHITE, fb);
            }
            ui_hairline(fb, y+cloud_row_height()-2, 44, 596, 0xc0);
        }
        char action[64];
        ui_snprintf(action, sizeof(action), UI_MSG("同步所选（%u）"), selected);
        ui_draw_button(fb, cloud_sync_selected_rect, action, selected > 0);
        ui_draw_button(fb, cloud_refresh_rect, UI_MSG("刷新"), false);
        ui_draw_button(fb, cloud_switch_folder_rect, UI_MSG("切换"), false);
        int pages = cloud_pages(status.count);
        ui_nav_draw_pager(fb, status.count, UI_MSG("项文件"), (int)s_cloud_page < pages ? s_cloud_page : 0, pages);
        if (status.count && status.message[0]) {
            char result[160];
            ui_snprintf(result,sizeof(result),"%s",status.message);
            cloud_fit(result,19,612);
            const int y = UI_NAV_PAGER_TOP + 4;
            const int px = ui_text_fit_px(UI_TEXT_CAPTION, result, 612, 28);
            ui_text_fixed_vc(fb, 342, y, px, result, EPD_DRAW_ALIGN_CENTER, false);
        }
    }
    ui_nav_draw(fb, 2);
}
// 同步消息不是页面切换；灰阶差分只更新改变的像素，不累积导航清屏次数。
// Sync messages are not navigation; gray differences update changed pixels without counting navigation cleanups.
static bool present(app_ctx_t *ctx,app_redraw_t redraw){
    if(redraw!=APP_REDRAW_PAGE&&redraw!=APP_REDRAW_AREA)return false;
    if (redraw == APP_REDRAW_AREA) {
        cloud_status_t status;
        cloud_get_status(&status);
        if (cloud_progress_only(&status)) {
            if (cloud_progress_changed(&status)) {
                cloud_draw_progress(ctx->fb, &status);
                s_cloud_drawn = status;
                guard_draw_result(ctx->hl, update_display_area_diff_with(ctx->hl, &E0470_WAVEFORM,
                                                                        MODE_GL16, cloud_progress_area));
            }
            return true;
        }
    }
    render(ctx,ctx->fb);
    guard_draw_result(ctx->hl,update_display_area_diff_with(ctx->hl,&E0470_WAVEFORM,MODE_GL16,(EpdRect){0,0,UI_LOCK_WIDTH,UI_LOCK_HEIGHT}));
    return true;
}
static void enter_service(app_ctx_t *ctx, cloud_service_t service) {
    s_cloud_onedrive = service == CLOUD_ONEDRIVE;
    s_cloud_folder_picker = false;
    cloud_use_service(service);
    s_cloud_page = s_cloud_seen = 0;
    s_cloud_drawn.busy = false;
    s_cloud_last_draw = ctx->now_ms;
    cloud_refresh();
}
static void enter(app_ctx_t *ctx) { enter_service(ctx, CLOUD_NUTSTORE); }
static void enter_onedrive(app_ctx_t *ctx) { enter_service(ctx, CLOUD_ONEDRIVE); }
static void close_session(app_ctx_t *ctx) {
    (void)ctx;
    cloud_close();
}
static void leave_service(app_ctx_t *ctx) {
    (void)ctx;
    cloud_leave();
}
static app_redraw_t tick(app_ctx_t *ctx) {
    read_pico_transfer_service_poll();
    if (ui_nav_notice_tick(ctx->now_ms)) return APP_REDRAW_PAGE;
    cloud_status_t status;
    cloud_get_status(&status);
    if (status.revision == s_cloud_seen || ctx->now_ms - s_cloud_last_draw < 1000)
        return APP_REDRAW_NONE;
    s_cloud_seen = status.revision;
    s_cloud_last_draw = ctx->now_ms;
    if (cloud_progress_only(&status))
        return cloud_progress_changed(&status) ? APP_REDRAW_AREA : APP_REDRAW_NONE;
    if (s_cloud_page * cloud_rows() >= status.count)
        s_cloud_page = 0;
    return APP_REDRAW_PAGE;
}
static app_redraw_t cloud_back(app_ctx_t *ctx) {
    cloud_cancel();
    ui_nav_request(ctx,2);
    return APP_REDRAW_NONE;
}
static app_redraw_t cloud_turn(const cloud_status_t *status, int direction) {
    if (s_cloud_folder_picker)
        return cloud_folder_picker_turn(&s_folder_picker, direction);
    int next = (int)s_cloud_page + direction;
    if (status->busy || next < 0 || next >= cloud_pages(status->count)) return APP_REDRAW_NONE;
    s_cloud_page = (unsigned)next;
    return APP_REDRAW_PAGE;
}

app_redraw_t cloud_folder_picker_turn(cloud_folder_picker_t *picker, int direction) {
    cloud_status_t status;
    cloud_get_status(&status);
    int next = (int)picker->page + direction;
    if (status.busy || !picker->requested || !status.folders_ready ||
        next < 0 || next >= cloud_pages(status.count)) return APP_REDRAW_NONE;
    picker->page = (unsigned)next;
    return APP_REDRAW_PAGE;
}

static cloud_folder_picker_result_t browse_folder(cloud_folder_picker_t *picker) {
    picker->page = 0;
    esp_err_t result = picker->service == CLOUD_ONEDRIVE ? cloud_onedrive_browse(picker->path)
                                                        : cloud_nutstore_browse(picker->path);
    picker->requested = result == ESP_OK;
    return CLOUD_FOLDER_PICKER_REDRAW;
}

void cloud_folder_picker_open(cloud_folder_picker_t *picker, cloud_service_t service) {
    picker->service = service;
    picker->path[0] = 0;
    browse_folder(picker);
}

static app_redraw_t leave_folder_picker(void) {
    s_cloud_folder_picker = false;
    s_cloud_page = 0;
    cloud_leave();
    cloud_refresh();
    return APP_REDRAW_PAGE;
}

cloud_folder_picker_result_t cloud_folder_picker_tap(cloud_folder_picker_t *picker, app_ctx_t *ctx, int x, int y) {
    cloud_status_t status;
    cloud_get_status(&status);
    if (ui_rect_hit(cloud_folder_cancel_rect, x, y)) return CLOUD_FOLDER_PICKER_CLOSE;
    if (status.busy) return CLOUD_FOLDER_PICKER_IGNORED;
    if (picker->path[0] && ui_rect_hit(cloud_parent_rect, x, y)) {
        char *slash = strrchr(picker->path, '/');
        if (!slash) slash = picker->path;
        *slash = 0;
        return browse_folder(picker);
    }
    const bool ready = picker->requested && status.folders_ready;
    if (ui_rect_hit(cloud_folder_confirm_rect, x, y)) {
        if (!ready) return browse_folder(picker);
        if (!picker->path[0] && picker->service == CLOUD_NUTSTORE) return CLOUD_FOLDER_PICKER_IGNORED;
        esp_err_t saved = picker->service == CLOUD_ONEDRIVE ? onedrive_save_folder(picker->path)
                                                           : cloud_nutstore_save_folder(picker->path);
        if (saved == ESP_OK) return CLOUD_FOLDER_PICKER_CLOSE;
        ui_nav_notice_show(UI_MSG("设置保存失败，请重试"), ctx->now_ms);
        return CLOUD_FOLDER_PICKER_REDRAW;
    }
    if (!ready) return CLOUD_FOLDER_PICKER_IGNORED;
    for (int direction = -1; direction <= 1; direction += 2)
        if (ui_rect_hit(ui_nav_pager_rect(direction), x, y))
            return cloud_folder_picker_turn(picker, direction) == APP_REDRAW_PAGE
                ? CLOUD_FOLDER_PICKER_REDRAW : CLOUD_FOLDER_PICKER_IGNORED;
    int row_y = y - UI_PAGE_Y(244);
    if (row_y < 0 || row_y >= cloud_rows() * cloud_row_height()) return CLOUD_FOLDER_PICKER_IGNORED;
    cloud_entry_t entry;
    if (!cloud_get_entry(picker->page * cloud_rows() + row_y / cloud_row_height(), &entry))
        return CLOUD_FOLDER_PICKER_IGNORED;
    char path[sizeof(picker->path)];
    int n = ui_snprintf(path, sizeof(path), "%s%s%s", picker->path,
                        picker->path[0] ? "/" : "", entry.href);
    if (n <= 0 || n >= (int)sizeof(path) || !cloud_relative_path(path)) {
        ui_nav_notice_show(UI_MSG("文件夹路径过长"), ctx->now_ms);
        return CLOUD_FOLDER_PICKER_REDRAW;
    }
    strcpy(picker->path, path);
    return browse_folder(picker);
}

static app_redraw_t gesture(app_ctx_t *ctx, const ui_gesture_event_t *ev) {
    cloud_status_t status;
    cloud_get_status(&status);
    if (ev->type == UI_GESTURE_SWIPE_U || ev->type == UI_GESTURE_SWIPE_L)
        return cloud_turn(&status, 1);
    if (ev->type == UI_GESTURE_SWIPE_D || ev->type == UI_GESTURE_SWIPE_R)
        return cloud_turn(&status, -1);
    if (ev->type != UI_GESTURE_TAP)
        return APP_REDRAW_NONE;
    int tab = ui_nav_hit(ev->x0, ev->y0);
    if (tab >= 0) {
        cloud_cancel();
        ui_nav_request(ctx, tab);
        return APP_REDRAW_NONE;
    }
    if (ui_nav_subpage_close_hit(ev))
        return s_cloud_folder_picker ? leave_folder_picker() : cloud_back(ctx);
    if (s_cloud_folder_picker) {
        cloud_folder_picker_result_t result = cloud_folder_picker_tap(&s_folder_picker, ctx, ev->x0, ev->y0);
        if (result == CLOUD_FOLDER_PICKER_CLOSE) return leave_folder_picker();
        return result == CLOUD_FOLDER_PICKER_REDRAW ? APP_REDRAW_PAGE : APP_REDRAW_NONE;
    }
    if (status.busy) {
        EpdRect cancel = {36, CLOUD_ACTION_TOP, 612, CLOUD_ACTION_HEIGHT};
        if (!status.cancel_requested && ui_rect_hit(cancel, ev->x0, ev->y0)) {
            cloud_cancel();
            return APP_REDRAW_PAGE;
        }
        return APP_REDRAW_NONE;
    }
    if (ui_rect_hit(cloud_refresh_rect, ev->x0, ev->y0)) {
        s_cloud_page = 0;
        cloud_refresh();
        return APP_REDRAW_PAGE;
    }
    for (int direction = -1; direction <= 1; direction += 2)
        if (ui_rect_hit(ui_nav_pager_rect(direction), ev->x0, ev->y0))
            return cloud_turn(&status, direction);
    const bool switching = ui_rect_hit(cloud_switch_folder_rect, ev->x0, ev->y0);
    if (switching && status.configured) {
        s_cloud_folder_picker = true;
        cloud_folder_picker_open(&s_folder_picker, s_cloud_onedrive ? CLOUD_ONEDRIVE : CLOUD_NUTSTORE);
        return APP_REDRAW_PAGE;
    }
    if (!status.configured && (switching || ui_rect_hit((EpdRect){36,UI_PAGE_Y(505),612,78}, ev->x0, ev->y0))) {
        extern const app_desc_t app_device_settings;
        if (s_cloud_onedrive) app_device_settings_request_onedrive_config();
        else app_device_settings_request_cloud_config();
        ctx->request_app = &app_device_settings;
        return APP_REDRAW_NONE;
    }
    if (ev->y0 >= UI_PAGE_Y(244) && ev->y0 < UI_PAGE_Y(244)+cloud_rows()*cloud_row_height()) {
        cloud_toggle(s_cloud_page * cloud_rows() + (ev->y0 - UI_PAGE_Y(244)) / cloud_row_height());
        return APP_REDRAW_PAGE;
    }
    if (ui_rect_hit(cloud_sync_selected_rect, ev->x0, ev->y0)) {
        cloud_download_selected();
        return APP_REDRAW_PAGE;
    }
    return APP_REDRAW_NONE;
}
static app_redraw_t key(app_ctx_t *ctx, int key) {
    if (key == UI_KEY_2) return s_cloud_folder_picker ? leave_folder_picker() : cloud_back(ctx);
    cloud_status_t status;
    cloud_get_status(&status);
    return cloud_turn(&status, key == UI_KEY_1 ? -1 : 1);
}
static bool no_menu(app_ctx_t *ctx) {
    (void)ctx;
    return false;
}
static bool prevent_idle_sleep(app_ctx_t *ctx){(void)ctx;cloud_status_t status;cloud_get_status(&status);return status.busy;}
const app_desc_t app_cloud = {.title = UI_MSG("坚果云"),
                              .detail = UI_MSG("勾选下载并离线阅读"),
                              .owns_keys = true,
                              .prevent_idle_sleep = prevent_idle_sleep,
                              .menu_handle_enabled = no_menu,
                              .on_enter = enter,
                              .on_exit = leave_service,
                              .on_before_lock = close_session,
                              .on_media_lost = close_session,
                              .render = render,
                              .present = present,
                              .on_tick = tick,
                              .on_gesture = gesture,
                              .on_key = key, .defer_middle_short = true};

const app_desc_t app_onedrive = {.title = "OneDrive",
                              .detail = UI_MSG("勾选下载并离线阅读"),
                              .owns_keys = true,
                              .prevent_idle_sleep = prevent_idle_sleep,
                              .menu_handle_enabled = no_menu,
                              .on_enter = enter_onedrive,
                              .on_exit = leave_service,
                              .on_before_lock = close_session,
                              .on_media_lost = close_session,
                              .render = render,
                              .present = present,
                              .on_tick = tick,
                              .on_gesture = gesture,
                              .on_key = key, .defer_middle_short = true};
