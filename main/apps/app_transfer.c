/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 *
 * 传书页负责两种接入模式生命周期、书源注入与状态展示；HTTP和文件接收属于独立组件。
 * Transfer page owns both network modes, storage injection and status; the component receives files.
 *
 * 冻结：按用户双模式要求提供热点与已有WiFi；离开传书时停服，配网后已连接的 STA 保持在线；深睡/断电会中断传输。
 * render只画快照；内置存储单文件上限由book_store提供，不格式化TF卡。
 * 上传并发扫描曾欠载，页内增加预填余量；离页停服后恢复，不改波形或像素时钟。
 * 用户要求设备端配网：停服后扫描选网，ASCII密码只在连接保存时写入，离开输入页即清空。
 * 用户验收要求无线传输停止后恢复进入前的位置；USB返回应用页，遗忘网络必须确认。
 * 用户修订：设置进入的无线网络页退出直接回设置，传书进入维持原路径。
 * 用户要求联网后提供网址二维码；热点用单码切换连接/网页，网络变更清除旧码。
 * 卡失效时停止并汇合接收任务，清除旧容量与二维码；当前请求不得切换存储源。
 * 配网列表与确认页底栏可切换主页面；密码页底部保留输入操作键，已连接的 STA 在离页后保活。
 * 正在上传时禁止主动切页；USB 退出必须先断开电脑再启动本机重新挂载。
 * Frozen: AP/STA transfer stops on exit while a provisioned connected STA stays online; deep sleep or power loss interrupts transfer.
 * Render only paints snapshots; book_store defines the flash file limit. Never format the TF card.
 * Concurrent uploads underrun scan queues; increase prefill until service exit without changing waveforms or pixel clocks.
 * User-requested device provisioning scans while stopped; save ASCII passwords only on connect and clear input on leaving the editor.
 * Wireless transfer returns to its entry origin; USB returns to Apps. Forgetting WiFi requires confirmation.
 * User revision: provisioning opened by Settings returns to Settings; upload provisioning keeps its original route.
 * User-requested URL QR follows network readiness; AP switches one code between joining and browsing, discarding stale codes on changes.
 * Lost media stops and joins reception and clears capacity/QR; never switch storage beneath an active request.
 * Provisioning lists and confirmation keep the main tabs active; the password editor keeps its input actions, and connected STA persists after exit.
 * Navigation waits for an active upload; USB exit disconnects the host before local remount.
 */
#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "app.h"
#include "app_content_open.h"
#include "app_first_setup.h"
#include "book_epub.h"
#include "book_store.h"
#include "book_progress.h"
#include "document_store.h"
#include "operation_log.h"
#include "book_title.h"
#include "display.h"
#include "e0470_epaper_waveform.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "read_pico_transfer.h"
#include "read_pico_sd.h"
#include "record_store_media.h"
#include "settings.h"
#include "file_references.h"
#include "shelf_perf.h"
#include "ttf_font.h"
#include "app_font_context.h"
#include "ui_gesture.h"
#include "ui_kit.h"
#include "ui_text_input.h"
#include "ui_menu.h"
#include "ui_nav.h"
#include "ui_prepare_splash.h"
#include "ui_wifi_qr.h"
#include "ui_standard_font.h"
#include "standard_font_install.h"
#include "usb_storage.h"
#include "pager_session.h"
#include "transfer_appearance.h"

static const char* TAG = "transfer_page";
static book_store_root_t s_root;
static read_pico_transfer_status_t s_status;
static bool s_start_pending, s_settle, s_any_changed;
static bool s_media_lost;
static int s_pressed = -1;
static read_pico_transfer_mode_t s_mode = READ_PICO_TRANSFER_MODE_AP;
static bool s_session_started;
static bool s_use_selected_wifi;
static int64_t s_poll_ms;
static uint64_t s_free;
static size_t s_heap_before, s_internal_before;
static EpdRect s_area;
static bool s_qr_url, s_qr_ready;
static char s_usb_message[96];
static bool s_usb_requested, s_wifi_setup_requested, s_wifi_settings_only;
static bool s_font_wifi_requested, s_font_wifi, s_font_wifi_returned;
static bool s_first_setup_wifi_requested, s_first_setup_wifi;
static bool s_wifi_upload_requested, s_hotspot_requested, s_direct_entry, s_usb_entry;
static bool s_usb_start_pending, s_usb_return_pending, s_usb_return_home;
static int64_t s_usb_retry_ms;
static bool s_usb_host_connected;
static uint64_t s_usb_capacity_bytes;

static bool transfer_book_file(const char *path) {
    const char *ext = strrchr(path, '.');
    return ext && (!strcasecmp(ext, ".epub") || !strcasecmp(ext, ".txt"));
}

static bool transfer_path_below(const char *path, const char *directory) {
    size_t n = strlen(directory);
    return !strncmp(path, directory, n) && (!path[n] || path[n] == '/');
}

static void transfer_directory_deleted(const char *path) {
    if (transfer_path_below(app_settings_books_dir(), path))
        (void)app_settings_set_books_dir("/sdcard/books");
    if (transfer_path_below(app_settings_fonts_dir(), path))
        (void)app_settings_set_fonts_dir("/sdcard/fonts");
}

static void transfer_directory_moved(const char *old_path, const char *new_path) {
    const char *selected[2] = {app_settings_books_dir(), app_settings_fonts_dir()};
    for (int i = 0; i < 2; ++i) {
        if (!transfer_path_below(selected[i], old_path)) continue;
        char updated[288];
        if (ui_snprintf(updated, sizeof(updated), "%s%s", new_path, selected[i] + strlen(old_path)) >= (int)sizeof(updated)) continue;
        bool saved = i == 0 ? app_settings_set_books_dir(updated) : app_settings_set_fonts_dir(updated);
        if (!saved) {
            if (i == 0) (void)app_settings_set_books_dir("/sdcard/books");
            else (void)app_settings_set_fonts_dir("/sdcard/fonts");
        }
    }
}

static esp_err_t transfer_book_changed(const char *path) {
    book_epub_metadata_forget(path);
    book_epub_metadata_schedule(path,record_store_media_epoch());
    return book_progress_forget(path);
}
static esp_err_t transfer_file_deleted(const char *path){
    book_epub_metadata_forget(path);
    if(transfer_book_file(path)){esp_err_t err=book_progress_forget(path);if(err!=ESP_OK)return err;(void)book_title_clear(path);}
    return ESP_OK;
}
static esp_err_t transfer_file_moved(const char *old_path,const char *new_path,uint32_t size){
    if(transfer_book_file(old_path)){
        book_progress_t progress={0};bool saved=book_progress_load(old_path,size,&progress);
        char last[BOOK_STORE_PATH_MAX]={0};bool was_last=book_progress_last_path(last,sizeof(last))&&!strcmp(last,old_path);
        esp_err_t err=saved?book_progress_save(new_path,&progress):ESP_OK;if(err!=ESP_OK)return err;
        err=book_progress_forget(old_path);if(err!=ESP_OK)return err;
        if(was_last){err=book_progress_set_last_path(new_path);if(err!=ESP_OK)return err;}
        (void)book_title_clear(old_path);
        book_epub_metadata_forget(old_path);
        book_epub_metadata_forget(new_path);
        book_epub_metadata_schedule(new_path,record_store_media_epoch());
    }
    return ESP_OK;
}


void app_transfer_request_method_picker(void) {
    s_usb_requested = s_hotspot_requested = s_wifi_upload_requested = s_wifi_setup_requested = false;
    s_font_wifi_requested = false;
    s_wifi_settings_only = false;
}

void app_transfer_request_usb_start(void) {
    s_usb_requested = true;
}

void app_transfer_request_wifi_setup(void) {
    s_wifi_setup_requested = true;
    s_wifi_settings_only = true;
    s_font_wifi_requested = false;
    s_first_setup_wifi_requested = false;
}

void app_transfer_request_standard_font_wifi(void) {
    app_transfer_request_wifi_setup();
    s_font_wifi_requested = true;
}

void app_transfer_request_first_setup_wifi(void) {
    app_transfer_request_standard_font_wifi();
    s_first_setup_wifi_requested = true;
}

void app_transfer_request_wifi_upload(void) {
    s_wifi_upload_requested = true;
    s_wifi_settings_only = false;
}

void app_transfer_request_hotspot_start(void) {
    s_hotspot_requested = true;
    s_wifi_settings_only = false;
}

static void clear_qr(void) {
    ui_wifi_qr_clear();
    s_qr_ready = false;
}

// 仅在网络快照变化或用户切换时编码，render与上传进度不触发编码。
// Encode only on network snapshot changes or user switching, never from render or upload progress.
static void prepare_qr(void) {
    clear_qr();
    if (!s_status.network_ready) return;
    s_qr_ready = s_qr_url || s_mode == READ_PICO_TRANSFER_MODE_STA
        ? ui_wifi_qr_prepare_url(s_status.url)
        : ui_wifi_qr_prepare(s_status.ssid, READ_PICO_TRANSFER_PASSWORD);
}

typedef enum { TRANSFER_METHODS, TRANSFER_HOME, TRANSFER_NETWORKS, TRANSFER_PASSWORD } transfer_view_t;
#define NETWORK_ROWS (network_rows())
static int network_rows(void) {
    if (s_first_setup_wifi) return 4;
    int n = ui_list_visible_rows(UI_PAGE_Y(465),852,ui_list_row_height(true));
    return n > 4 ? 4 : n;
}
#define PASSWORD_MAX 64
static transfer_view_t s_view;
static read_pico_transfer_network_t s_networks[READ_PICO_TRANSFER_SCAN_MAX], s_selected;
static size_t s_network_count, s_network_page;
static bool s_scan_pending, s_network_connect_pending, s_saved_configured, s_forget_confirm;
static char s_saved_ssid[33], s_password[PASSWORD_MAX + 1], s_network_message[96], s_method_message[96];
static ui_text_input_t s_password_input;
static esp_err_t s_scan_error;

static void render(app_ctx_t* ctx, uint8_t* fb);
static void stop_session(void);
static bool stop_upload_if_idle(void);

static void transfer_header(uint8_t *fb, const char *title) {
    ui_nav_status(fb);
    ui_nav_subpage_header(fb, title, ui_text_effective_px(34));
}

enum { METHOD_WIFI, METHOD_HOTSPOT, METHOD_USB, METHOD_COUNT };

static EpdRect method_control_rect(int id) {
    return (EpdRect){36,UI_PAGE_Y(224 + id * 112), 612, 112};
}

static void draw_file_type_rows(uint8_t *fb, int top, bool locations) {
    static const struct {
        const char *name, *formats, *folder;
    } types[] = {
        {UI_MSG("书籍"), "EPUB / TXT", "books"},
        {UI_MSG("文档"), "MD", "markdown"},
        {UI_MSG("字体"), "TTF", "fonts"},
        {UI_MSG("图片"), "PNG / JPG / JPEG", "pictures"},
    };
    const int row_height = 48;
    for (size_t i = 0; i < sizeof(types) / sizeof(types[0]); ++i) {
        int y = top + (int)i * row_height;
        const char *value = locations ? types[i].folder : types[i].formats;
        int px = ui_text_fit_px(20, types[i].name, 200, row_height - 10);
        ui_text_fixed_vc(fb, 64, y + row_height / 2, px, types[i].name, EPD_DRAW_ALIGN_LEFT, false);
        px = ui_text_fit_px(20, value, 312, row_height - 10);
        ui_text_fixed_vc(fb, 620, y + row_height / 2, px, value, EPD_DRAW_ALIGN_RIGHT, false);
        if (i + 1 < sizeof(types) / sizeof(types[0]))
            ui_hairline(fb, y + row_height, 36, 612, UI_GRAY_ITEM_LINE);
    }
}

// S05：入口只负责选择传输方式，具体服务信息留给下一页。
// S05 keeps method selection separate from the service details shown on the next page.
static void draw_methods(uint8_t *fb) {
    ui_clear_page(fb);
    epd_fill_rect((EpdRect){0, 0, UI_LOCK_WIDTH, UI_NAV_TOP}, UI_GRAY_WHITE, fb);
    transfer_header(fb, UI_MSG("文件传输"));
    ui_text(fb, 42,UI_PAGE_Y(180), 21, UI_MSG("选择方式"), EPD_DRAW_ALIGN_LEFT, false);
    static const char *titles[] = {"WiFi", UI_MSG("热点"), UI_MSG("USB 读卡")};
    static const char *details[] = {
        UI_MSG("与手机或电脑连接同一个无线网络"),
        UI_MSG("由 Pico 创建临时网络，离线也能传文件"),
        UI_MSG("连接数据线，在电脑上管理 TF 卡文件"),
    };
    static const ui_icon_t icons[] = {UI_ICON_WIFI, UI_ICON_ROUTER, UI_ICON_USB};
    for (int i = 0; i < METHOD_COUNT; ++i) {
        EpdRect row = method_control_rect(i);
        if (s_pressed == i) epd_fill_rect(row,UI_GRAY_ITEM_LINE,fb);
        if (i) ui_hairline(fb,row.y,row.x,row.width,UI_GRAY_ITEM_LINE);
        int cy = row.y + row.height / 2;
        ui_draw_icon(fb,72,cy,30,icons[i],0x6a);
        ui_text_fixed_vc(fb,112,cy - 21,ui_text_effective_px(27),titles[i],EPD_DRAW_ALIGN_LEFT,false);
        int px = ui_text_fit_px(19,details[i],470,28);
        ui_text_fixed_vc(fb,112,cy + 23,px,details[i],EPD_DRAW_ALIGN_LEFT,false);
        ui_text_vc(fb, 617, cy, 29, "›", EPD_DRAW_ALIGN_CENTER, false);
    }
    EpdRect last = method_control_rect(METHOD_COUNT - 1);
    ui_hairline(fb,last.y + last.height,last.x,last.width,UI_GRAY_ITEM_LINE);
    if (s_method_message[0]) {
        int y = last.y + last.height + 30;
        ui_hairline(fb,y,last.x,last.width,UI_GRAY_ITEM_LINE);
        ui_hairline(fb,y + 74,last.x,last.width,UI_GRAY_ITEM_LINE);
        ui_text_vc(fb,342,y + 38,20,s_method_message,EPD_DRAW_ALIGN_CENTER,false);
    }
    ui_text(fb,42,UI_NAV_TOP-252,UI_TEXT_CAPTION,UI_MSG("支持的文件格式"),EPD_DRAW_ALIGN_LEFT,false);
    draw_file_type_rows(fb,UI_NAV_TOP-208,false);
    ui_nav_draw(fb, 2);
}

/* ---- 设备端配网 / Device provisioning ---- */
static void fit_label(char* text, int px, int width) {
    while (*text && ttf_text_width_px(px, text) > width) {
        size_t n = strlen(text) - 1;
        while (n && ((unsigned char)text[n] & 0xc0) == 0x80) --n;
        text[n] = 0;
    }
}

static void clear_password(void) {
    volatile char* p = s_password;
    for (size_t i = 0; i < sizeof(s_password); ++i) p[i] = 0;
    ui_text_input_clear(&s_password_input);
}

static EpdRect network_control_rect(int id) {
    if (s_forget_confirm && (id == 11 || id == 12)) return ui_nav_action_button(id-11, 2);
    if (s_first_setup_wifi) {
        if (id >= 0 && id < NETWORK_ROWS) return (EpdRect){36,698 + id*64,612,64};
        if (id == 6) return (EpdRect){384,632,110,60};
        if (id == 11) return (EpdRect){506,632,142,60};
    } else {
        if (id >= 0 && id < NETWORK_ROWS) return (EpdRect){36,UI_PAGE_Y(465 + id * ui_list_row_height(true)), 612, ui_list_row_height(true)};
        if (id == 6) return (EpdRect){501,UI_PAGE_Y(244), 123, 56};
        if (id == 11) return (EpdRect){501,UI_PAGE_Y(315), 123, 52};
    }
    bool paged = s_network_count > NETWORK_ROWS;
    int action_y = s_first_setup_wifi ? 962 : UI_PAGE_Y(873);
    if (id == 7) return paged ? (EpdRect){36,action_y,64,66} : (EpdRect){0};
    if (id == 8) return paged ? (EpdRect){112,action_y,460,66} : (EpdRect){36,action_y,612,66};
    if (id == 9) return paged ? (EpdRect){584,action_y,64,66} : (EpdRect){0};
    return (EpdRect){0};
}





static ui_action_card_t forget_card(void) {
    const int caption = ui_text_line_height(UI_TEXT_CAPTION);
    ui_action_card_t card = ui_nav_action_card(s_network_message[0] ? caption+12 : 0);
    card.top += card.path_height;
    card.close.y += card.path_height;
    return card;
}

static void draw_forget_card(uint8_t *fb) {
    ui_action_card_t card = forget_card();
    ui_nav_draw_action_card(fb,card);
    ui_nav_close_in(fb,card.close);
    int body = ui_text_line_height(UI_TEXT_BODY), caption = ui_text_line_height(UI_TEXT_CAPTION);
    ui_text_vc(fb,36,card.top+20+body/2,UI_TEXT_BODY,UI_MSG("遗忘网络"),EPD_DRAW_ALIGN_LEFT,false);
    char name[sizeof(s_saved_ssid)];
    ui_snprintf(name,sizeof(name),"%s",s_saved_ssid);
    if (s_network_message[0]) {
        ui_text_vc(fb,36,card.top+card.header_height+caption/2,UI_TEXT_CAPTION,
                   s_network_message,EPD_DRAW_ALIGN_LEFT,false);
    }
    fit_label(name,UI_TEXT_CAPTION,card.close.x-52);
    ui_text_vc(fb,36,card.top+20+body+caption/2,UI_TEXT_CAPTION,name,EPD_DRAW_ALIGN_LEFT,false);
    const char *const labels[] = {UI_MSG("确认遗忘"),UI_MSG("取消")};
    ui_nav_draw_action_row(fb,labels,2);
}

// 配网操作用无边框文字按钮，分区与列表共用系统分割线。
// Provisioning uses borderless text actions and shared section/item dividers.
static void network_button(uint8_t *fb, int id, const char *label) {
    EpdRect rect = network_control_rect(id);
    if (s_pressed == id) epd_fill_rect(rect,UI_GRAY_ITEM_LINE,fb);
    ui_text_vc(fb, rect.x + rect.width / 2, rect.y + rect.height / 2, 24, label,
               EPD_DRAW_ALIGN_CENTER, false);
}

static void draw_setup_networks(uint8_t *fb) {
    ui_nav_status(fb);
    ui_setup_brand_draw(fb);
    ui_text_vc(fb,342,593,UI_TEXT_TITLE,UI_MSG("无线网络"),EPD_DRAW_ALIGN_CENTER,false);
    if (s_saved_configured) {
        int px = ui_text_fit_px(UI_TEXT_CAPTION,s_saved_ssid,330,40);
        ui_text_fixed_vc(fb,42,662,px,s_saved_ssid,EPD_DRAW_ALIGN_LEFT,false);
        network_button(fb,6,s_status.network_ready ? UI_MSG("断开") : UI_MSG("连接"));
        network_button(fb,11,UI_MSG("遗忘网络"));
    } else {
        ui_text_vc(fb,342,662,UI_TEXT_CAPTION,UI_MSG("请从下方列表选择 2.4 GHz WiFi"),
                   EPD_DRAW_ALIGN_CENTER,false);
    }
    if (s_scan_pending || !s_network_count) {
        const char *message = s_scan_pending ? UI_MSG("正在扫描 2.4 GHz WiFi") :
            s_scan_error == ESP_OK ? UI_MSG("没有发现可用网络") : UI_MSG("扫描没有完成");
        ui_text_vc(fb,342,827,UI_TEXT_CAPTION,message,EPD_DRAW_ALIGN_CENTER,false);
    }
    for (int row = 0; !s_scan_pending && row < NETWORK_ROWS; ++row) {
        size_t index = s_network_page * NETWORK_ROWS + row;
        if (index >= s_network_count) break;
        const read_pico_transfer_network_t *network = &s_networks[index];
        EpdRect rect = network_control_rect(row);
        int y = rect.y + rect.height/2;
        if (s_pressed == row) epd_fill_rect(rect,UI_GRAY_ITEM_LINE,fb);
        ui_hairline(fb,rect.y,rect.x,rect.width,UI_GRAY_ITEM_LINE);
        ui_nav_wifi_icon(fb,61,y,24,UI_GRAY_BLACK);
        int px = ui_text_fit_px(UI_TEXT_BODY,network->ssid,346,45);
        ui_text_fixed_vc(fb,88,y,px,network->ssid,EPD_DRAW_ALIGN_LEFT,false);
        const char *security = !network->supported ? UI_MSG("暂不支持") :
            network->requires_password ? UI_MSG("需要密码") : UI_MSG("开放网络");
        px = ui_text_fit_px(UI_TEXT_CAPTION,security,176,33);
        ui_text_fixed_vc(fb,636,y,px,security,EPD_DRAW_ALIGN_RIGHT,false);
    }
    ui_hairline(fb,954,36,612,UI_GRAY_SECTION_LINE);
    if (s_network_count > NETWORK_ROWS) {
        network_button(fb,7,"‹");
        network_button(fb,9,"›");
    }
    network_button(fb,8,s_scan_error == ESP_OK ? UI_MSG("重新扫描") : UI_MSG("重试扫描"));
    if (s_network_message[0]) {
        int px = ui_text_fit_px(UI_TEXT_CAPTION,s_network_message,612,32);
        ui_text_fixed_vc(fb,342,1055,px,s_network_message,EPD_DRAW_ALIGN_CENTER,false);
    }
    if (s_forget_confirm) draw_forget_card(fb);
    else ui_setup_nav_draw(fb,true);
}

static void draw_networks(uint8_t* fb) {
    ui_clear_page(fb);
    if (s_first_setup_wifi) {
        draw_setup_networks(fb);
        return;
    }
    epd_fill_rect((EpdRect){0, 0, UI_LOCK_WIDTH, UI_NAV_TOP}, UI_GRAY_WHITE, fb);
    transfer_header(fb, UI_MSG("无线网络"));
    ui_text(fb, 42,UI_PAGE_Y(182), 24, UI_MSG("当前网络"), EPD_DRAW_ALIGN_LEFT, false);
    if (s_saved_configured) {
        char saved[40]; ui_snprintf(saved, sizeof(saved), "%s", s_saved_ssid); fit_label(saved, 29, 375);
        ui_nav_wifi_icon(fb, 74,UI_PAGE_Y(265), 28, UI_GRAY_BLACK);
        ui_text(fb, 104,UI_PAGE_Y(243), 29, saved, EPD_DRAW_ALIGN_LEFT, false);
        const char *state = s_status.network_ready ? UI_MSG("已连接") :
            s_network_connect_pending || s_status.state == READ_PICO_TRANSFER_STARTING ? UI_MSG("正在连接…") : UI_MSG("已保存 · 尚未连接");
        ui_text(fb, 64,UI_PAGE_Y(297), 23, state, EPD_DRAW_ALIGN_LEFT, false);
        char address[80];
        const char *url = !strncmp(s_status.url, "http://", 7) ? s_status.url + 7 : s_status.url;
        ui_snprintf(address, sizeof(address), "%.79s", s_status.network_ready ? url[0] ? url : UI_MSG("已连接，可传书和对时") : UI_MSG("连接后可传书和对时"));
        fit_label(address, 21, 419);
        ui_text(fb, 64,UI_PAGE_Y(336), 21, address, EPD_DRAW_ALIGN_LEFT, false);
        network_button(fb, 6, s_status.network_ready ? UI_MSG("断开") : UI_MSG("连接"));
        if (s_pressed == 11) epd_fill_rect(network_control_rect(11),UI_GRAY_ITEM_LINE,fb);
        ui_text_vc(fb, 563,UI_PAGE_Y(341), 21, UI_MSG("遗忘网络"), EPD_DRAW_ALIGN_CENTER, false);
    } else {
        ui_text(fb, 64,UI_PAGE_Y(253), 29, UI_MSG("尚未保存网络"), EPD_DRAW_ALIGN_LEFT, false);
        ui_text(fb, 64,UI_PAGE_Y(312), 23, UI_MSG("请从下方列表选择 2.4 GHz WiFi"), EPD_DRAW_ALIGN_LEFT, false);
    }
    char count[64];
    ui_snprintf(count, sizeof(count), UI_MSG("%u 个 · %u/%u 页"), (unsigned)s_network_count,
             (unsigned)s_network_page + 1, (unsigned)(s_network_count ? (s_network_count + NETWORK_ROWS - 1) / NETWORK_ROWS : 1));
    epd_fill_rect((EpdRect){36,UI_PAGE_Y(400),612,2},UI_GRAY_SECTION_LINE,fb);
    ui_text(fb, 42,UI_PAGE_Y(418), 24, UI_MSG("附近网络"), EPD_DRAW_ALIGN_LEFT, false);
    ui_text(fb, 642,UI_PAGE_Y(420), 21, count, EPD_DRAW_ALIGN_RIGHT, false);
    if (s_scan_pending) {
        ui_text_vc(fb, 342,UI_PAGE_Y(655), 25, UI_MSG("正在扫描 2.4 GHz WiFi"), EPD_DRAW_ALIGN_CENTER, false);
    } else if (!s_network_count) {
        ui_text_vc(fb, 342,UI_PAGE_Y(620), 27, s_scan_error == ESP_OK ? UI_MSG("没有发现可用网络") : UI_MSG("扫描没有完成"),
                   EPD_DRAW_ALIGN_CENTER, false);
        ui_text_vc(fb, 342,UI_PAGE_Y(678), 22, s_scan_error == ESP_OK ? UI_MSG("请靠近路由器后重新扫描") : UI_MSG("点下方按钮自动重试"),
                   EPD_DRAW_ALIGN_CENTER, false);
    }
    for (int row = 0; !s_scan_pending && row < NETWORK_ROWS; ++row) {
        size_t index = s_network_page * NETWORK_ROWS + row;
        if (index >= s_network_count) break;
        const read_pico_transfer_network_t* network = &s_networks[index];
        EpdRect rect = network_control_rect(row);
        if (s_pressed == row) epd_fill_rect(rect,UI_GRAY_ITEM_LINE,fb);
        if (row) epd_fill_rect((EpdRect){36, rect.y, 612, 2}, UI_GRAY_ITEM_LINE, fb);
        char name[33], detail[64];
        ui_snprintf(name, sizeof(name), "%s", network->ssid);
        fit_label(name, 28, 520);
        ui_text_vc(fb, 64, rect.y+12+ui_text_line_height(UI_TEXT_BODY)/2, UI_TEXT_BODY, name, EPD_DRAW_ALIGN_LEFT, false);
        ui_snprintf(detail, sizeof(detail), "%s · %s", network->rssi > -60 ? UI_MSG("信号强") : network->rssi > -75 ? UI_MSG("信号良好") : UI_MSG("信号一般"),
                 !network->supported ? UI_MSG("暂不支持") : network->requires_password ? UI_MSG("需要密码") : UI_MSG("开放网络"));
        ui_text_fixed_vc(fb, 64, rect.y+12+ui_text_line_height(UI_TEXT_BODY)+ui_text_line_height(UI_TEXT_CAPTION)/2, ui_text_effective_px(UI_TEXT_CAPTION), detail, EPD_DRAW_ALIGN_LEFT, false);
        ui_text_vc(fb, 615, rect.y+rect.height/2, UI_TEXT_BODY, "›", EPD_DRAW_ALIGN_CENTER, false);
    }
    epd_fill_rect((EpdRect){36,UI_PAGE_Y(856),612,2},UI_GRAY_SECTION_LINE,fb);
    if (s_network_count > NETWORK_ROWS) {
        network_button(fb, 7, "‹");
        network_button(fb, 9, "›");
    }
    network_button(fb, 8, s_scan_error == ESP_OK ? UI_MSG("重新扫描") : UI_MSG("重试扫描"));
    if (s_network_count <= NETWORK_ROWS) ui_draw_icon(fb, 597,UI_PAGE_Y(906), 32, UI_ICON_ROTATE_CW, UI_GRAY_BLACK);
    ui_text(fb, 42,UI_PAGE_Y(976), 21, UI_MSG("支持 2.4 GHz WiFi（信道 1–13）"), EPD_DRAW_ALIGN_LEFT, false);
    char message[96];
    ui_snprintf(message, sizeof(message), "%s", s_network_message[0] ? s_network_message :
             s_status.network_ready ? UI_MSG("退出此页后，WiFi 仍保持连接。") : UI_MSG("连接后，可退出此页继续使用。"));
    fit_label(message, 21, 600);
    ui_text(fb, 42,UI_PAGE_Y(1014), 21, message, EPD_DRAW_ALIGN_LEFT, false);
    if (s_forget_confirm) draw_forget_card(fb);
    ui_nav_draw(fb, 3);
}

static void draw_password(uint8_t *fb){
    ui_text_input_draw(fb,&s_password_input,UI_MSG("连接 WiFi"),s_selected.ssid,NULL,UI_MSG("连接"),s_network_message);
}

static void queue_network_start(read_pico_transfer_mode_t mode,bool use_selected_wifi) {
    s_use_selected_wifi=use_selected_wifi;
    s_mode = mode;
    s_qr_url = mode == READ_PICO_TRANSFER_MODE_STA;
    clear_qr();
    s_view = s_wifi_settings_only ? TRANSFER_NETWORKS : TRANSFER_HOME;
    s_forget_confirm = false;
    s_scan_pending = false;
    s_pressed = -1;
    clear_password();
    memset(&s_status, 0, sizeof(s_status));
    s_status.mode = s_mode;
    read_pico_transfer_get_saved_wifi(s_status.wifi_ssid, &s_status.wifi_configured);
    s_saved_configured = s_status.wifi_configured;
    ui_snprintf(s_saved_ssid, sizeof(s_saved_ssid), "%s", s_status.wifi_ssid);
    if (s_wifi_settings_only) {
        s_network_connect_pending = true;
        ui_snprintf(s_network_message, sizeof(s_network_message), UI_MSG("正在连接 %s…"), s_status.wifi_ssid);
    } else s_start_pending = true;
}

static bool enter_networks(void) {
    if (!read_pico_transfer_try_stop_if_idle()) return false;
    stop_session();
    s_start_pending = false;
    s_view = TRANSFER_NETWORKS;
    s_forget_confirm = false;
    s_network_count = s_network_page = 0;
    s_scan_pending = true;
    s_scan_error = ESP_OK;
    s_network_message[0] = 0;
    s_saved_ssid[0] = 0;
    s_saved_configured = false;
    read_pico_transfer_get_saved_wifi(s_saved_ssid, &s_saved_configured);
    clear_password();
    return true;
}

static bool start_hotspot_service(void) {
    if (!read_pico_transfer_try_stop_if_idle()) return false;
    stop_session();
    s_mode = READ_PICO_TRANSFER_MODE_AP;
    s_qr_url = false;
    clear_qr();
    memset(&s_status, 0, sizeof(s_status));
    s_status.mode = s_mode;
    s_start_pending = true;
    s_view = TRANSFER_HOME;
    s_method_message[0] = 0;
    return true;
}

// 提示页先呈现，下一轮才同步扫描；输入页不轮询已停服的传书状态。
// Present the scan notice first, scan synchronously next tick, and do not poll stopped transfer state in the editor.
static app_redraw_t network_ui_tick(app_ctx_t* ctx) {
    if (s_view != TRANSFER_NETWORKS || s_forget_confirm || ctx->consumed) return APP_REDRAW_NONE;
    if (s_network_connect_pending) {
        s_network_connect_pending = false;
        read_pico_transfer_cfg_t cfg = {.mode = READ_PICO_TRANSFER_MODE_STA, .network_only = true,.use_selected_wifi=s_use_selected_wifi};
        esp_err_t err = read_pico_transfer_start(&cfg);
        s_session_started = err == ESP_OK;
        read_pico_transfer_get_status(&s_status);
        s_saved_configured=s_status.wifi_configured;ui_snprintf(s_saved_ssid,sizeof(s_saved_ssid),"%s",s_status.wifi_ssid);
        if(err==ESP_ERR_NOT_FOUND&&s_status.wifi_configured)ui_snprintf(s_network_message,sizeof(s_network_message),UI_MSG("附近未找到已保存的WiFi"));
        else if (err != ESP_OK) ui_snprintf(s_network_message, sizeof(s_network_message), UI_MSG("连接启动失败，请重试"));
        return APP_REDRAW_PAGE;
    }
    if (s_session_started) {
        read_pico_transfer_service_poll();
        read_pico_transfer_status_t next = {0};
        read_pico_transfer_get_status(&next);
        bool changed = next.state != s_status.state || next.network_ready != s_status.network_ready ||
                       next.last_error != s_status.last_error || strcmp(next.wifi_ssid,s_status.wifi_ssid);
        s_status = next;
        s_saved_configured=s_status.wifi_configured;ui_snprintf(s_saved_ssid,sizeof(s_saved_ssid),"%s",s_status.wifi_ssid);
        if (s_status.network_ready) ui_snprintf(s_network_message, sizeof(s_network_message), UI_MSG("连接成功"));
        else if (s_status.state == READ_PICO_TRANSFER_ERROR) ui_snprintf(s_network_message, sizeof(s_network_message), UI_MSG("连接失败，请检查密码或信号"));
        else if(s_status.state==READ_PICO_TRANSFER_STARTING)ui_snprintf(s_network_message,sizeof(s_network_message),UI_MSG("正在连接 %s…"),s_status.wifi_ssid);
        return changed ? APP_REDRAW_PAGE : APP_REDRAW_NONE;
    }
    if (!s_scan_pending) return APP_REDRAW_NONE;
    s_scan_pending = false;
    s_network_count = s_network_page = 0;
    // The scan notice is already in the framebuffer. Drop rebuildable glyph
    // bitmaps before starting WiFi, then recreate them while drawing the result.
    // This prevents the hosted radio from competing with the UI cache at init.
    ttf_font_cache_clear();
    esp_err_t err = read_pico_transfer_scan_wifi(s_networks, &s_network_count);
    s_scan_error = err;
    if (err != ESP_OK) {
        s_network_count = 0;
        ui_snprintf(s_network_message, sizeof(s_network_message), "%s",
                 err == ESP_ERR_NO_MEM ? UI_MSG("内存已清理，请点下方按钮重试") : UI_MSG("扫描失败，请点下方按钮重试"));
    }
    else if (!s_network_count) ui_snprintf(s_network_message, sizeof(s_network_message), UI_MSG("未发现网络，请靠近路由器后重扫"));
    else s_network_message[0] = 0;
    s_pressed = -1;
    return APP_REDRAW_PAGE;
}

static int provisioning_hit(uint16_t x, uint16_t y) {
    if (s_forget_confirm) {
        for (int i = 11; i <= 12; ++i) if (ui_rect_hit(network_control_rect(i), x, y)) return i;
        return -1;
    }
    if (s_view == TRANSFER_PASSWORD) {
        return -1;
    } else {
        for (int i = 0; i < 12; ++i) {
            if (i < NETWORK_ROWS && (s_scan_pending || s_network_page * NETWORK_ROWS + i >= s_network_count)) continue;
            if ((i == 6 || i == 11) && !s_saved_configured) continue;
            if (ui_rect_hit(network_control_rect(i), x, y)) return i;
        }
    }
    return -1;
}

static app_redraw_t provisioning_action(int id) {
    if (s_forget_confirm) {
        if (id == 12) { s_forget_confirm = false; s_network_message[0] = 0; }
        else if (id == 11) {
            if (s_session_started) stop_session();
            esp_err_t err = read_pico_transfer_forget_wifi();
            if (err == ESP_OK) {
                s_forget_confirm = false;
                s_saved_configured=false;s_saved_ssid[0]=0;
                read_pico_transfer_get_saved_wifi(s_saved_ssid,&s_saved_configured);
                ui_snprintf(s_network_message, sizeof(s_network_message), UI_MSG("已遗忘网络"));
            } else ui_snprintf(s_network_message, sizeof(s_network_message), UI_MSG("遗忘失败，请重试或取消"));
        }
        return APP_REDRAW_PAGE;
    }
    if (s_view == TRANSFER_NETWORKS) {
        if (id < NETWORK_ROWS) {
            s_selected = s_networks[s_network_page * NETWORK_ROWS + id];
            if (!s_selected.supported) {
                ui_snprintf(s_network_message, sizeof(s_network_message), UI_MSG("此网络认证暂不支持，请选择其他网络"));
                return APP_REDRAW_PAGE;
            }
            if(s_session_started&&!stop_upload_if_idle()){
                ui_snprintf(s_network_message,sizeof(s_network_message),UI_MSG("正在传输，请完成后再更换网络"));return APP_REDRAW_PAGE;
            }
            esp_err_t remembered=read_pico_transfer_select_saved_wifi(s_selected.ssid);
            if(remembered==ESP_OK){queue_network_start(READ_PICO_TRANSFER_MODE_STA,true);return APP_REDRAW_PAGE;}
            if(remembered!=ESP_ERR_NOT_FOUND){ui_snprintf(s_network_message,sizeof(s_network_message),UI_MSG("读取已保存网络失败，请重试"));return APP_REDRAW_PAGE;}
            if (!s_selected.requires_password) {
                esp_err_t err = read_pico_transfer_save_wifi(s_selected.ssid, "");
                if (err == ESP_OK) {
                    queue_network_start(READ_PICO_TRANSFER_MODE_STA,true);
                    return APP_REDRAW_PAGE;
                }
                ui_snprintf(s_network_message, sizeof(s_network_message), UI_MSG("开放网络保存失败，请重试"));
                return APP_REDRAW_PAGE;
            }
            clear_password();
            s_network_message[0] = 0;
            ui_text_input_open(&s_password_input,s_password,sizeof(s_password),false,true,UI_INPUT_ENGLISH);
            s_view = TRANSFER_PASSWORD;
        } else if (id == 6) {
            if (s_status.network_ready) {
                if (!stop_upload_if_idle()) {
                    ui_snprintf(s_network_message, sizeof(s_network_message), UI_MSG("正在传输，请完成后再断开"));
                    return APP_REDRAW_PAGE;
                }
                s_network_connect_pending = false;
                ui_snprintf(s_network_message, sizeof(s_network_message), UI_MSG("已断开，连接信息保留"));
            } else queue_network_start(READ_PICO_TRANSFER_MODE_STA,false);
        }
        else if (id == 7 && s_network_page) --s_network_page;
        else if (id == 8) {
            if (s_session_started) stop_session();
            s_scan_pending = true; s_scan_error = ESP_OK; s_network_message[0] = 0;
        }
        else if (id == 9 && (s_network_page + 1) * NETWORK_ROWS < s_network_count) ++s_network_page;
        else if (id == 10) queue_network_start(s_mode,false);
        else if (id == 11) { s_forget_confirm = true; s_network_message[0] = 0; }
        return APP_REDRAW_PAGE;
    }
    return APP_REDRAW_NONE;
}
static app_redraw_t cancel_password(void) {
    clear_password();
    s_network_message[0]=0;
    s_view=TRANSFER_NETWORKS;
    return APP_REDRAW_PAGE;
}
static app_redraw_t password_gesture(app_ctx_t *ctx,const ui_gesture_event_t *ev){
    ui_input_result_t result=ui_text_input_gesture(&s_password_input,ev);
    if(result==UI_INPUT_NONE)return APP_REDRAW_NONE;
    if(result==UI_INPUT_CANCEL)return cancel_password();
    if(result==UI_INPUT_DONE){
        size_t len=strlen(s_password);
        if(s_selected.requires_password&&len<8)ui_snprintf(s_network_message,sizeof(s_network_message),UI_MSG("加密网络密码至少 8 个字符"));
        else {
            esp_err_t err=read_pico_transfer_save_wifi(s_selected.ssid,s_selected.requires_password?s_password:"");
            if(err==ESP_OK){clear_password();queue_network_start(READ_PICO_TRANSFER_MODE_STA,true);return APP_REDRAW_PAGE;}
            ui_snprintf(s_network_message,sizeof(s_network_message),"%s",err==ESP_ERR_INVALID_ARG?UI_MSG("密码须 8–63 字符或 64 位十六进制"):UI_MSG("保存失败，输入已保留，请重试"));
        }
    } else s_network_message[0]=0;
    render(ctx,ctx->fb);s_area=ui_text_input_area();s_settle=true;return APP_REDRAW_AREA;
}

static app_redraw_t provisioning_gesture(app_ctx_t* ctx, const ui_gesture_event_t* ev) {
    int old = s_pressed;
    int origin = provisioning_hit(ev->x0, ev->y0);
    s_pressed = ev->type == UI_GESTURE_PRESS ? origin : -1;
    bool action = ev->type == UI_GESTURE_TAP && old >= 0 && old == origin && provisioning_hit(ev->x, ev->y) == origin;
    EpdRect old_rect = network_control_rect(old >= 0 ? old : origin >= 0 ? origin : 0);
    if (action) {
        app_redraw_t redraw = provisioning_action(origin);
        if (redraw == APP_REDRAW_PAGE) return redraw;
        render(ctx, ctx->fb);
        EpdRect controls = s_first_setup_wifi ? (EpdRect){36,632,612,450} :
            (EpdRect){UI_MARGIN,UI_PAGE_Y(240),ui_content_width(),744};
        s_area = ui_rect_union(old_rect, controls);
        s_settle = false;
        return APP_REDRAW_AREA;
    }
    if (old == s_pressed) return APP_REDRAW_NONE;
    render(ctx, ctx->fb);
    s_area = old_rect;
    s_settle = false;
    return APP_REDRAW_AREA;
}

static app_redraw_t forget_card_gesture(const ui_gesture_event_t *ev) {
    if (ev->type != UI_GESTURE_TAP) return APP_REDRAW_NONE;
    ui_action_card_t card = forget_card();
    if ((ev->y0 < card.top && ev->y < card.top) ||
        (ev->y0 >= UI_NAV_TOP && ev->y >= UI_NAV_TOP) ||
        (ui_rect_hit(card.close,ev->x0,ev->y0) && ui_rect_hit(card.close,ev->x,ev->y)))
        return provisioning_action(12);
    int origin = provisioning_hit(ev->x0,ev->y0);
    if (origin >= 0 && provisioning_hit(ev->x,ev->y) == origin) return provisioning_action(origin);
    return APP_REDRAW_NONE;
}

static EpdRect status_rect(void) { return (EpdRect){36,UI_PAGE_Y(676), 612, 270}; }
static uint64_t free_bytes(void* arg) { return book_store_free_bytes(arg); }

static void draw_status(uint8_t* fb) {
    EpdRect area = status_rect();
    ui_clear_rect_fast(fb, area);
    epd_fill_rect((EpdRect){area.x,area.y,area.width,2},UI_GRAY_SECTION_LINE,fb);
    epd_fill_rect((EpdRect){area.x,area.y+area.height-2,area.width,2},UI_GRAY_ITEM_LINE,fb);
    const char* state = UI_MSG("网络已停止");
    if (s_start_pending || s_status.state == READ_PICO_TRANSFER_STARTING) state = UI_MSG("正在准备传书…");
    else if (s_status.state == READ_PICO_TRANSFER_READY) state = UI_MSG("等待上传");
    else if (s_status.state == READ_PICO_TRANSFER_UPLOADING) state = UI_MSG("正在接收");
    else if (s_status.state == READ_PICO_TRANSFER_ERROR) state = s_status.network_ready ? UI_MSG("上传失败，请重试") :
        s_mode == READ_PICO_TRANSFER_MODE_AP ? UI_MSG("热点传书未启动") : UI_MSG("WiFi 传书未启动");
    if (s_media_lost) state = UI_MSG("存储已移除，传书已停止");
    ui_text(fb, area.x + 28, area.y + 24, 26, state, EPD_DRAW_ALIGN_LEFT, false);
    char line[256];
    if (s_media_lost) ui_snprintf(line, sizeof(line), UI_MSG("重新进入传书可使用内置存储"));
    else if (s_status.state == READ_PICO_TRANSFER_ERROR && !s_status.network_ready){
        if(s_status.last_error==ESP_ERR_NOT_FOUND&&s_status.wifi_configured&&s_mode==READ_PICO_TRANSFER_MODE_STA)ui_snprintf(line,sizeof(line),UI_MSG("附近未找到已保存的WiFi，请前往设置"));
        else ui_snprintf(line, sizeof(line), UI_MSG("原因：%s"), esp_err_to_name(s_status.last_error));
    }
    else if (s_mode == READ_PICO_TRANSFER_MODE_AP)
        ui_snprintf(line, sizeof(line), UI_MSG("已连接 %u 台 · 已完成 %u 个文件"), s_status.sta_count, s_status.done_count);
    else ui_snprintf(line, sizeof(line), UI_MSG("同网浏览器上传 · 已完成 %u 个文件"), s_status.done_count);
    ui_text(fb, area.x + 28, area.y + 68, 19, line, EPD_DRAW_ALIGN_LEFT, false);
    ui_snprintf(line, sizeof(line), "%s", s_status.cur_name);
    while (*line && ttf_text_width_px(ui_text_effective_px(19), line) > area.width - 280) {
        size_t n = strlen(line) - 1;
        while (n && ((unsigned char)line[n] & 0xc0) == 0x80) --n;
        line[n] = 0;
    }
    ui_text(fb, area.x + 28, area.y + 108, 19, line[0] ? line : UI_MSG("尚无正在传输的文件"), EPD_DRAW_ALIGN_LEFT, false);
    ui_snprintf(line, sizeof(line), "%.1f / %.1f MB", s_status.cur_bytes / 1048576.0, s_status.cur_total / 1048576.0);
    ui_text(fb, area.x + area.width - 28, area.y + 108, 19, line, EPD_DRAW_ALIGN_RIGHT, false);
    EpdRect track = {area.x + 28, area.y + 150, area.width - 56, 10};
    ui_fill_round_rect(fb, track, 5, 0xc8);
    if (s_status.cur_total) {
        uint64_t width = (uint64_t)s_status.cur_bytes * track.width / s_status.cur_total;
        track.width = width > (uint64_t)track.width ? track.width : (int)width;
        ui_fill_round_rect(fb, track, 5, UI_GRAY_BLACK);
    }
    char capacity[112];
    if (s_media_lost) ui_snprintf(capacity, sizeof(capacity), UI_MSG("TF 卡已移除，原存储已停用"));
    else ui_snprintf(capacity, sizeof(capacity), UI_MSG("%s · 剩余 %.1f MB%s"), s_root.is_flash ? UI_MSG("内置") : UI_MSG("TF 卡"),
                  s_free / 1048576.0, s_root.is_flash ? UI_MSG(" · 单文件 ≤ 1 MB") : "");
    ui_text(fb, area.x + 28, area.y + 190, 18, capacity, EPD_DRAW_ALIGN_LEFT, false);
    const char *hint = s_status.last_error != ESP_OK ? UI_MSG("传输未完成，请检查网络后重试")
        : UI_MSG("同名文件会覆盖；完成后自动更新书架");
    int hint_px = ui_text_fit_px(18, hint, area.width - 56, 32);
    ui_text_fixed_ink_top(fb, area.x + 28, area.y + 228, hint_px, hint, EPD_DRAW_ALIGN_LEFT);
}

static EpdRect control_rect(int id) {
    if (id == 0) return (EpdRect){36,UI_PAGE_Y(608), 296, 56};
    if (id == 1) return (EpdRect){352,UI_PAGE_Y(608), 296, 56};
    if (id == 2) return (EpdRect){36,UI_PAGE_Y(976), 612, 76};
    return (EpdRect){0};
}

static void draw_stop_button(uint8_t *fb, const char *label) {
    EpdRect rect = control_rect(2);
    if (s_pressed == 2) ui_draw_pressed_round_rect(fb, rect, UI_BTN_RADIUS);
    ui_draw_button(fb, rect, label, false);
}

static void render(app_ctx_t* ctx, uint8_t* fb) {
    (void)ctx;
    if (s_usb_entry) {
        ui_clear_page(fb);
        bool active = usb_storage_active();
        transfer_header(fb, UI_MSG("USB 读卡"));
        ui_text(fb, 42,UI_PAGE_Y(181), 20, UI_MSG("连接状态"), EPD_DRAW_ALIGN_LEFT, false);
        const char *state = s_usb_return_pending ? UI_MSG("正在重新挂载 TF 卡…") :
            s_usb_start_pending ? UI_MSG("正在准备 TF 卡") :
            !active ? UI_MSG("USB 读卡未开启") :
            s_usb_host_connected ? UI_MSG("电脑已连接") : UI_MSG("等待电脑连接");
        ui_text(fb, 64,UI_PAGE_Y(241), 31, state, EPD_DRAW_ALIGN_LEFT, false);
        if (active) {
            ui_text(fb, 64,UI_PAGE_Y(296), 20, UI_MSG("磁盘名称  SD_CARD"), EPD_DRAW_ALIGN_LEFT, false);
            char size[64];
            ui_snprintf(size, sizeof(size), UI_MSG("TF 卡容量  %.1f GB"), s_usb_capacity_bytes / 1073741824.0);
            ui_text(fb, 64,UI_PAGE_Y(337), 20, size, EPD_DRAW_ALIGN_LEFT, false);
        }
        if (s_usb_message[0]) {
            int px = ui_text_fit_px(20,s_usb_message,556,30);
            ui_text_fixed_vc(fb,64,UI_PAGE_Y(active ? 382 : 312),px,s_usb_message,EPD_DRAW_ALIGN_LEFT,false);
        }

        ui_text(fb, 42,UI_PAGE_Y(450), 20, UI_MSG("文件存放位置"), EPD_DRAW_ALIGN_LEFT, false);
        epd_fill_rect((EpdRect){36,UI_PAGE_Y(422),612,2},UI_GRAY_SECTION_LINE,fb);
        draw_file_type_rows(fb,UI_PAGE_Y(492),true);

        ui_text(fb, 42,UI_PAGE_Y(740), 20, UI_MSG("完成传输"), EPD_DRAW_ALIGN_LEFT, false);
        epd_fill_rect((EpdRect){36,UI_PAGE_Y(712),612,2},UI_GRAY_SECTION_LINE,fb);
        ui_text(fb, 64,UI_PAGE_Y(802), 21, UI_MSG("1  在电脑上等待复制完成"), EPD_DRAW_ALIGN_LEFT, false);
        ui_text(fb, 64,UI_PAGE_Y(855), 21, UI_MSG("2  安全弹出 SD_CARD，再结束读卡"), EPD_DRAW_ALIGN_LEFT, false);
        if (!s_usb_return_pending)
            draw_stop_button(fb, active ? UI_MSG("结束 USB 读卡") : UI_MSG("返回"));
        ui_nav_draw(fb, 2);
        return;
    }
    if (s_view == TRANSFER_METHODS) { draw_methods(fb); return; }
    if (s_view == TRANSFER_NETWORKS) { draw_networks(fb); return; }
    if (s_view == TRANSFER_PASSWORD) { draw_password(fb); return; }
    ui_clear_page(fb);
    transfer_header(fb, s_mode == READ_PICO_TRANSFER_MODE_AP ? UI_MSG("热点传输") : UI_MSG("WiFi传输"));
    EpdRect connection = {36,UI_PAGE_Y(168), 612, 132};
    epd_fill_rect((EpdRect){connection.x,connection.y+connection.height,connection.width,2},UI_GRAY_ITEM_LINE,fb);
    char name[64];
    ui_snprintf(name, sizeof(name), "%s", s_mode == READ_PICO_TRANSFER_MODE_AP ? s_status.ssid : s_status.wifi_ssid);
    if (!name[0]) ui_snprintf(name, sizeof(name), "%s", s_mode == READ_PICO_TRANSFER_MODE_AP ? UI_MSG("Pico 热点") : UI_MSG("已保存的 WiFi"));
    fit_label(name, 26, 420);
    ui_text(fb, 66,UI_PAGE_Y(190), 26, name, EPD_DRAW_ALIGN_LEFT, false);
    char password_label[64];
    const char *connection_hint;
    if (s_mode == READ_PICO_TRANSFER_MODE_AP) {
        ui_snprintf(password_label, sizeof(password_label), UI_MSG("口令：%s"), READ_PICO_TRANSFER_PASSWORD);
        connection_hint = password_label;
    } else {
        connection_hint = s_status.network_ready ? UI_MSG("设备已连接；手机需同网") :
            s_start_pending || s_status.state == READ_PICO_TRANSFER_STARTING ? UI_MSG("正在连接已保存网络…") :
            s_status.wifi_configured ? UI_MSG("已保存，尚未连接") : UI_MSG("尚未选择 WiFi");
    }
    int hint_px = ui_text_fit_px(19, connection_hint, 350, 32);
    ui_text_fixed_ink_top(fb, 66,UI_PAGE_Y(236), hint_px, connection_hint, EPD_DRAW_ALIGN_LEFT);
    ui_text_vc(fb, 605,UI_PAGE_Y(234), 20, s_status.network_ready ? UI_MSG("服务已开启") : UI_MSG("准备中"), EPD_DRAW_ALIGN_RIGHT, false);
    int url_px = UI_PX_CAPTION;
    while (url_px > 14 && ttf_text_width_px(url_px, s_status.url) > 560) --url_px;
    if (s_status.network_ready && s_qr_ready)
        ui_wifi_qr_draw(fb, (EpdRect){222,UI_PAGE_Y(330), 240, 240});
    else {
        ui_text_vc(fb, 342,UI_PAGE_Y(450), 22, s_start_pending ? UI_MSG("正在生成二维码…") : UI_MSG("等待网络地址…"), EPD_DRAW_ALIGN_CENTER, false);
    }
    if (s_mode == READ_PICO_TRANSFER_MODE_AP) {
        ui_text_vc(fb, 342,UI_PAGE_Y(583), 20,
                   s_status.network_ready ? s_status.url : UI_MSG("热点就绪后显示访问地址"),
                   EPD_DRAW_ALIGN_CENTER, false);
        for (int i = 0; i < 2; ++i) {
            EpdRect tab = control_rect(i);
            ui_fill_round_rect(fb, tab, 18, (s_qr_url == (i == 1)) ? 0x42 : UI_GRAY_WHITE);
            ui_draw_round_rect(fb, tab, 18, 0x92);
            ui_text_vc(fb, tab.x + tab.width / 2, tab.y + tab.height / 2, 21,
                       i ? UI_MSG("打开传书网页") : UI_MSG("连接 Pico 热点"), EPD_DRAW_ALIGN_CENTER, s_qr_url == (i == 1));
        }
    } else {
        ui_text_vc(fb, 342,UI_PAGE_Y(602), url_px,
                   s_status.network_ready ? s_status.url : UI_MSG("服务启动后显示访问地址"), EPD_DRAW_ALIGN_CENTER, false);
        ui_text_vc(fb, 342,UI_PAGE_Y(642), 18, UI_MSG("手机或电脑扫码后，即可在浏览器上传内容"), EPD_DRAW_ALIGN_CENTER, false);
    }
    draw_status(fb);
    draw_stop_button(fb,
                     s_mode == READ_PICO_TRANSFER_MODE_AP && s_status.state == READ_PICO_TRANSFER_ERROR && !s_status.network_ready
                         ? UI_MSG("重试热点传书") : UI_MSG("停止传输服务"));
    ui_nav_draw(fb, 2);
}

static void queue_usb_start(void) {
    read_pico_sd_info_t info = {0};
    s_usb_capacity_bytes = read_pico_sd_get_info(&info) == ESP_OK ? info.capacity_bytes : 0;
    s_usb_entry = s_usb_start_pending = true;
    s_usb_return_pending = s_usb_return_home = s_usb_host_connected = false;
    s_usb_retry_ms = 0;
    s_view = TRANSFER_HOME;
    s_usb_message[0] = 0;
}

static void on_enter(app_ctx_t* ctx) {
    s_font_wifi = s_wifi_setup_requested && s_font_wifi_requested;
    s_first_setup_wifi = s_font_wifi && s_first_setup_wifi_requested;
    s_first_setup_wifi_requested = false;
    s_font_wifi_requested = s_font_wifi_returned = false;
#ifndef IFINK_NAV_REFRESH_TRACE
    shelf_perf_finish();shelf_perf_poll(!usb_storage_active());
#endif
    (void)ctx;
    if(!usb_storage_active())transfer_appearance_cleanup();
    display_set_bulk_io(true);
    s_media_lost = false;
    memset(&s_status, 0, sizeof(s_status));
    s_qr_url = s_mode == READ_PICO_TRANSFER_MODE_STA;
    clear_qr();
    memset(&s_root, 0, sizeof(s_root));
    s_heap_before = heap_caps_get_free_size(MALLOC_CAP_8BIT);
    s_internal_before = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    s_start_pending = false;s_use_selected_wifi=false;
    s_usb_message[0] = 0;
    s_usb_start_pending = s_usb_return_pending = s_usb_return_home = false;
    s_usb_retry_ms = 0;
    s_usb_host_connected = false;
    s_usb_capacity_bytes = 0;
    s_method_message[0] = 0;
    s_view = TRANSFER_METHODS;
    s_direct_entry = s_usb_requested || s_wifi_upload_requested || s_hotspot_requested;
    s_usb_entry = s_usb_requested;
    s_forget_confirm = false;
    s_scan_pending = false;
    s_network_connect_pending = false;
    clear_password();
    s_session_started = false;
    s_pressed = -1;
    s_settle = s_any_changed = false;
    s_status.mode = s_mode;
    read_pico_transfer_get_saved_wifi(s_status.wifi_ssid, &s_status.wifi_configured);
    s_poll_ms = 0;
    s_free = 0;
    if (s_usb_requested) {
        s_usb_requested = false;
        queue_usb_start();
    } else if (s_hotspot_requested) {
        s_hotspot_requested = false;
        if (!start_hotspot_service()) {
            s_view = TRANSFER_HOME;
            s_status.state = READ_PICO_TRANSFER_ERROR;
            ui_snprintf(s_method_message, sizeof(s_method_message), UI_MSG("传输正在结束，请稍后再试"));
        }
    } else if (s_wifi_upload_requested) {
        s_wifi_upload_requested = false;
        // 配网页可能留下常驻的仅联网会话；传书前先释放它再启动上传服务。
        // Provisioning may leave a network-only session alive; release it before starting upload.
        if (s_status.wifi_configured && read_pico_transfer_try_stop_if_idle())
            queue_network_start(READ_PICO_TRANSFER_MODE_STA,false);
        else if (s_status.wifi_configured) {
            s_view = TRANSFER_HOME;
            s_status.state = READ_PICO_TRANSFER_ERROR;
            ui_snprintf(s_method_message, sizeof(s_method_message), UI_MSG("传输正在结束，请稍后再试"));
        }
        else if (!enter_networks()) {
            s_view = TRANSFER_NETWORKS;
            s_scan_pending = false;
            ui_snprintf(s_network_message, sizeof(s_network_message), UI_MSG("网络正在结束，请稍后再试"));
        }
    } else if (s_wifi_setup_requested) {
        s_wifi_setup_requested = false;
        read_pico_transfer_get_status(&s_status);
        if (s_status.network_ready && s_status.mode == READ_PICO_TRANSFER_MODE_STA) {
            s_session_started = true;
            s_view = TRANSFER_NETWORKS;
            s_saved_configured = s_status.wifi_configured;
            ui_snprintf(s_saved_ssid, sizeof(s_saved_ssid), "%s", s_status.wifi_ssid);
            ui_snprintf(s_network_message, sizeof(s_network_message), UI_MSG("连接成功"));
        } else {
            (void)enter_networks();
        }
    } else {
        s_wifi_settings_only = false;
    }
}

static void stop_session(void) {
    clear_qr();
    // 停服后读最终计数，保留本页跨模式文件变更的记录。
    // Join reception before reading counts and retain file changes across mode switches.
    read_pico_transfer_stop();
    transfer_appearance_cleanup();
    read_pico_transfer_get_status(&s_status);
    if (s_session_started && s_status.changed_count) s_any_changed = true;
    s_session_started = false;
}

static bool stop_upload_if_idle(void) {
    if (!read_pico_transfer_try_stop_if_idle()) return false;
    stop_session();
    s_start_pending = false;
    return true;
}

// 必须先等待 HTTP 退出，再清除旧根；不会让在途请求写到另一存储。
// Join HTTP before clearing the old root; in-flight requests never move to another storage.
static void transfer_on_media_lost(app_ctx_t* ctx) {
    (void)ctx;
    if (s_usb_entry || s_root.is_flash) return;
    stop_session();
    s_start_pending = s_scan_pending = false;
    s_view = s_direct_entry ? TRANSFER_HOME : TRANSFER_METHODS;
    clear_password();
    s_pressed = -1;
    s_free = 0;
    memset(&s_root, 0, sizeof(s_root));
    s_media_lost = true;
    s_settle = false;
}

static void transfer_on_exit(app_ctx_t* ctx) {
    (void)ctx;
    s_usb_start_pending = s_usb_return_pending = false;
    if (usb_storage_active()) {
        esp_err_t err = usb_storage_stop();
        if (err == ESP_OK) s_any_changed = true;
        else ESP_LOGW(TAG, "USB remained active on page exit: %s", esp_err_to_name(err));
    }
    clear_password();
    s_scan_pending = s_network_connect_pending = false;
    read_pico_transfer_status_t latest = {0};
    read_pico_transfer_get_status(&latest);
    bool keep_sta = s_wifi_settings_only && latest.network_ready &&
                    latest.mode == READ_PICO_TRANSFER_MODE_STA;
    if (keep_sta) {
        clear_qr();
        s_session_started = false; // 全局循环接管保活；再次进页会从组件状态恢复。
    } else stop_session();
    if (s_font_wifi && !s_first_setup_wifi) ui_standard_font_wifi_finished(s_font_wifi_returned);
    s_first_setup_wifi = false;
    s_font_wifi = s_font_wifi_returned = false;
    s_wifi_settings_only = false;
    s_usb_entry = false;
    s_direct_entry = false;
    display_set_bulk_io(false);
    if (s_any_changed){book_store_notify_changed();app_font_activate_system();}
    ESP_LOGI(TAG, "leave keep_sta=%d heap before=%u after=%u internal_before=%u internal_after=%u",
             keep_sta,
             (unsigned)s_heap_before, (unsigned)heap_caps_get_free_size(MALLOC_CAP_8BIT),
             (unsigned)s_internal_before, (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
}

static app_redraw_t finish_usb_return(app_ctx_t *ctx) {
    read_pico_sd_info_t info = {0};
    esp_err_t err = read_pico_sd_get_info(&info);
    if (err == ESP_ERR_NOT_FINISHED) return APP_REDRAW_NONE;

    s_usb_return_pending = s_usb_entry = s_usb_host_connected = false;
    s_usb_message[0] = 0;
    s_pressed = -1;
    s_view = TRANSFER_METHODS;
    if (err == ESP_OK && info.mounted) {
        if (s_any_changed) book_store_notify_changed();
        s_any_changed = false;
        app_font_activate_system();
        s_method_message[0] = 0;
    } else {
        ui_snprintf(s_method_message,sizeof(s_method_message),UI_MSG("TF 卡不可用"));
    }
    if (s_usb_return_home) {
        ui_nav_request(ctx,0);
        return APP_REDRAW_NONE;
    }
    return APP_REDRAW_PAGE;
}

static app_redraw_t on_tick(app_ctx_t* ctx) {
    read_pico_transfer_editor_poll();
    if (s_usb_entry) {
        if (s_usb_return_pending) {
            if (s_usb_retry_ms && ctx->now_ms - s_usb_retry_ms < 250) return APP_REDRAW_NONE;
            s_usb_retry_ms = ctx->now_ms;
            return finish_usb_return(ctx);
        }
        if (!s_usb_start_pending) {
            bool connected = usb_storage_connected();
            if (connected == s_usb_host_connected) return APP_REDRAW_NONE;
            s_usb_host_connected = connected;
            return APP_REDRAW_PAGE;
        }
        if (s_usb_retry_ms && ctx->now_ms - s_usb_retry_ms < 250) return APP_REDRAW_NONE;
        s_usb_retry_ms = ctx->now_ms;
        if (app_book_flush_pending() != ESP_OK) {
            s_usb_start_pending = false;
            ui_snprintf(s_usb_message, sizeof(s_usb_message), "%s", UI_MSG("保存失败，请重试"));
            return APP_REDRAW_PAGE;
        }
        if (!pager_radio_idle()) {
            s_usb_start_pending = false;
            ui_snprintf(s_usb_message,sizeof(s_usb_message),"%s",UI_MSG("蓝牙尚未停止，请重试"));
            return APP_REDRAW_PAGE;
        }
        operation_log_finish();
#ifdef IFINK_NAV_REFRESH_TRACE
        // Keep Wi-Fi transfer in the capture and export before handing the card to USB.
        shelf_perf_finish();
        shelf_perf_poll(!usb_storage_active());
#endif
        esp_err_t err = usb_storage_start();
        if (err == ESP_ERR_NOT_FINISHED) return APP_REDRAW_NONE;
        s_usb_start_pending = false;
        s_usb_host_connected = usb_storage_connected();
        if (err != ESP_OK)
            ui_snprintf(s_usb_message, sizeof(s_usb_message), UI_MSG("USB 模式启动失败：%s"), esp_err_to_name(err));
        else s_usb_message[0] = 0;
        return APP_REDRAW_PAGE;
    }
    if (usb_storage_active()) return APP_REDRAW_NONE;
    if (s_view == TRANSFER_METHODS) return APP_REDRAW_NONE;
    if (s_view != TRANSFER_HOME) {
        app_redraw_t redraw = network_ui_tick(ctx);
        if (s_font_wifi && s_view == TRANSFER_NETWORKS && !s_forget_confirm && standard_font_wifi_ready()) {
            s_font_wifi_returned = true;
            ctx->request_return = true;
            return APP_REDRAW_NONE;
        }
        return redraw;
    }
    if (s_start_pending) {
        s_start_pending = false;
        // 传书模式也应在启动无线电前释放可重建字形，避免内部内存不足。
        // Release rebuildable glyphs before starting the radio for uploads too.
        ttf_font_cache_clear();
        esp_err_t err = pager_radio_idle() ? book_store_upload_root(&s_root) : ESP_ERR_INVALID_STATE;
        if (err == ESP_OK) {
            s_media_lost = false;
            s_free = book_store_free_bytes(&s_root);
            read_pico_transfer_cfg_t cfg = {.mode = s_mode,.use_selected_wifi=s_use_selected_wifi, .root_dir = s_root.path, .is_flash = s_root.is_flash,
                .file_limit = book_store_file_limit(&s_root), .free_bytes_cb = free_bytes, .free_bytes_ctx = &s_root,
                .file_changed_cb = transfer_book_changed, .document_import_cb = document_store_import_local, .file_deleted_cb = transfer_file_deleted,
                .file_moved_cb = transfer_file_moved,
                .directory_deleted_cb = transfer_directory_deleted,
                .directory_moved_cb = transfer_directory_moved,
                .file_edit_begin_cb = file_references_begin, .file_edit_end_cb = file_references_finish,
                .wallpaper_set_cb = NULL,
                .editor_cb = transfer_appearance_dispatch, .path_write_allowed_cb = transfer_appearance_path_writable,
                .title_get_cb = NULL, .title_set_cb = NULL};
            err = read_pico_transfer_start(&cfg);
            s_session_started = err == ESP_OK;
            read_pico_transfer_get_status(&s_status);
            if (err == ESP_OK) s_free = book_store_free_bytes(&s_root);
        }
        s_status.mode = s_mode;
        if (err != ESP_OK) { s_status.state = READ_PICO_TRANSFER_ERROR; s_status.last_error = err; }
        if (err == ESP_OK) prepare_qr();
        else clear_qr();
        ESP_LOGI(TAG, "start root=%s result=%s", s_root.path, esp_err_to_name(err));
        return APP_REDRAW_PAGE;
    }
    if (ctx->consumed || ctx->now_ms - s_poll_ms < 2000) return APP_REDRAW_NONE;
    s_poll_ms = ctx->now_ms;
    read_pico_transfer_service_poll();
    read_pico_transfer_status_t next = {0};
    read_pico_transfer_get_status(&next);
    // 接收期间让屏幕保持静止，网页端显示实时进度；避免刷屏与写卡争用。
    // Keep the panel still during reception; the browser owns live progress.
    if (next.state == READ_PICO_TRANSFER_UPLOADING && s_status.state == READ_PICO_TRANSFER_UPLOADING) {
        s_status.cur_bytes = next.cur_bytes;
        s_status.sta_count = next.sta_count;
        return APP_REDRAW_NONE;
    }
    if (s_status.state == READ_PICO_TRANSFER_ERROR && next.state == READ_PICO_TRANSFER_STOPPED) return APP_REDRAW_NONE;
    bool network_changed = next.network_ready != s_status.network_ready ||
        next.mode != s_status.mode || strcmp(next.ssid, s_status.ssid) ||
        next.wifi_configured != s_status.wifi_configured || strcmp(next.url, s_status.url) ||
        strcmp(next.wifi_ssid, s_status.wifi_ssid);
    if (!network_changed && next.state == s_status.state && next.sta_count == s_status.sta_count &&
        next.cur_bytes == s_status.cur_bytes && next.cur_total == s_status.cur_total &&
        next.done_count == s_status.done_count && next.changed_count == s_status.changed_count && next.last_error == s_status.last_error &&
        !strcmp(next.cur_name, s_status.cur_name)) return APP_REDRAW_NONE;
    s_settle = next.changed_count != s_status.changed_count || next.done_count != s_status.done_count ||
        (s_status.state == READ_PICO_TRANSFER_UPLOADING && next.state != READ_PICO_TRANSFER_UPLOADING);
    s_status = next;
    // 二维码在状态区之外；网络变化时，整页刷新优先于上传完成的局刷。
    // The QR lives outside the status area, so a network change takes priority.
    if (network_changed) {
        prepare_qr();
        s_free = book_store_free_bytes(&s_root);
        s_settle = false;
        return APP_REDRAW_PAGE;
    }
    if (s_settle) s_free = book_store_free_bytes(&s_root);
    draw_status(ctx->fb);
    s_area = status_rect();
    return APP_REDRAW_AREA;
}

static int hit_control(uint16_t x, uint16_t y) {
    if (s_usb_entry || usb_storage_active()) return ui_rect_hit(control_rect(2), x, y) ? 2 : -1;
    if (s_mode == READ_PICO_TRANSFER_MODE_AP && s_view == TRANSFER_HOME)
        for (int i = 0; i < 2; ++i) if (ui_rect_hit(control_rect(i), x, y)) return i;
    return ui_rect_hit(control_rect(2), x, y) ? 2 : -1;
}

static int hit_method(uint16_t x, uint16_t y) {
    for (int i = 0; i < METHOD_COUNT; ++i) if (ui_rect_hit(method_control_rect(i), x, y)) return i;
    return -1;
}

static app_redraw_t stop_usb_for_navigation(app_ctx_t *ctx, bool home) {
    if (s_usb_return_pending) return APP_REDRAW_NONE;
    s_usb_start_pending = false;
    if (usb_storage_active()) {
        esp_err_t err = usb_storage_stop();
        if (err != ESP_OK) {
            ui_snprintf(s_usb_message, sizeof(s_usb_message), UI_MSG("USB 写入未完成：%s，请在电脑弹出后重试"), esp_err_to_name(err));
            return APP_REDRAW_PAGE;
        }
        s_any_changed = true;
    }
    if (s_direct_entry) {
        ui_nav_request(ctx,home ? 0 : 2);
        return APP_REDRAW_NONE;
    }
    // USB 驱动退出后 TF 卡异步重挂，等待结果再回方式列表。/ Wait for the asynchronous remount before returning to the method picker.
    s_usb_return_pending = true;
    s_usb_return_home = home;
    s_usb_retry_ms = ctx->now_ms;
    s_usb_message[0] = 0;
    app_redraw_t redraw = finish_usb_return(ctx);
    return s_usb_return_pending ? APP_REDRAW_PAGE : redraw;
}

static app_redraw_t method_gesture(app_ctx_t *ctx, const ui_gesture_event_t *ev) {
    int old = s_pressed;
    int origin = hit_method(ev->x0, ev->y0);
    s_pressed = ev->type == UI_GESTURE_PRESS ? origin : -1;
    if (ev->type == UI_GESTURE_TAP && old >= 0 && old == origin && hit_method(ev->x, ev->y) == origin) {
        if (origin == METHOD_WIFI) {
            if (s_status.wifi_configured) {
                if (stop_upload_if_idle()) {
                    queue_network_start(READ_PICO_TRANSFER_MODE_STA,false);
                    s_method_message[0] = 0;
                    return APP_REDRAW_PAGE;
                }
            } else if (enter_networks()) return APP_REDRAW_PAGE;
            ui_snprintf(s_method_message, sizeof(s_method_message), UI_MSG("传输正在结束，请稍后再试"));
        } else if (origin == METHOD_HOTSPOT) {
            if (start_hotspot_service()) return APP_REDRAW_PAGE;
            ui_snprintf(s_method_message, sizeof(s_method_message), UI_MSG("传输正在结束，请稍后再试"));
        } else if (origin == METHOD_USB) {
            if (stop_upload_if_idle()) queue_usb_start();
            else ui_snprintf(s_method_message,sizeof(s_method_message),UI_MSG("传输正在结束，请稍后再试"));
        }
        return APP_REDRAW_PAGE;
    }
    if (old == s_pressed) return APP_REDRAW_NONE;
    // 按下反馈只刷新单行；整页刷新会取消尚未松手的手势，导致入口无法点击。
    // Refresh only the pressed row; a page redraw cancels the active gesture before its tap.
    render(ctx, ctx->fb);
    s_area = method_control_rect(old >= 0 ? old : s_pressed);
    s_settle = false;
    return APP_REDRAW_AREA;
}

static app_redraw_t transfer_back(app_ctx_t *ctx) {
    if (s_usb_entry || usb_storage_active()) return stop_usb_for_navigation(ctx, false);
    if (s_view == TRANSFER_PASSWORD) return cancel_password();
    if (s_font_wifi && !s_forget_confirm) {
        if (s_first_setup_wifi) app_first_setup_back_from_wifi();
        s_font_wifi_returned = true;
        ctx->request_return = true;
        return APP_REDRAW_NONE;
    }
    if (s_view == TRANSFER_NETWORKS) {
        if (s_forget_confirm) return provisioning_action(12);
        if (s_wifi_settings_only) { ui_nav_request(ctx,3); return APP_REDRAW_NONE; }
        if (s_direct_entry) { ctx->request_return = true; return APP_REDRAW_NONE; }
        s_view = TRANSFER_METHODS; return APP_REDRAW_PAGE;
    }
    if (s_view == TRANSFER_HOME) {
        if (!stop_upload_if_idle()) return APP_REDRAW_NONE;
        if (s_direct_entry) { ctx->request_return = true; return APP_REDRAW_NONE; }
        s_view = TRANSFER_METHODS;
        return APP_REDRAW_PAGE;
    }
    ctx->request_return = true;
    return APP_REDRAW_NONE;
}

static app_redraw_t on_gesture(app_ctx_t* ctx, const ui_gesture_event_t* ev) {
    if (s_usb_return_pending || s_status.state == READ_PICO_TRANSFER_UPLOADING) return APP_REDRAW_NONE;
    if(s_view==TRANSFER_PASSWORD)return password_gesture(ctx,ev);
    if(s_view==TRANSFER_NETWORKS&&s_forget_confirm)return forget_card_gesture(ev);
    if (s_first_setup_wifi && ev->type == UI_GESTURE_TAP) {
        EpdRect previous = ui_setup_nav_rect(false), next = ui_setup_nav_rect(true);
        if (ui_rect_hit(previous,ev->x0,ev->y0) && ui_rect_hit(previous,ev->x,ev->y))
            return transfer_back(ctx);
        if (ui_rect_hit(next,ev->x0,ev->y0) && ui_rect_hit(next,ev->x,ev->y)) {
            app_first_setup_skip_wifi();
            ctx->request_return = true;
            return APP_REDRAW_NONE;
        }
    }
    if (ev->type == UI_GESTURE_TAP && !s_first_setup_wifi && !s_usb_entry && !usb_storage_active()) {
        int tab = ui_nav_hit(ev->x0, ev->y0);
        if (tab >= 0 && tab == ui_nav_hit(ev->x, ev->y)) {
            if (s_view == TRANSFER_HOME && !stop_upload_if_idle()) return APP_REDRAW_NONE;
            s_pressed = -1;
            ui_nav_request(ctx, tab);
            return APP_REDRAW_NONE;
        }
    }
    if (!s_first_setup_wifi && ui_nav_subpage_close_hit(ev)) return transfer_back(ctx);
    if (s_view == TRANSFER_METHODS) return method_gesture(ctx, ev);
    if (s_view != TRANSFER_HOME) return provisioning_gesture(ctx, ev);
    int old = s_pressed;
    int origin = hit_control(ev->x0, ev->y0);
    s_pressed = ev->type == UI_GESTURE_PRESS ? origin : -1;
    if (ev->type == UI_GESTURE_TAP && old >= 0 && old == origin &&
        hit_control(ev->x, ev->y) == origin) {
        if (s_usb_entry) {
            return stop_usb_for_navigation(ctx, false);
        }
        if (origin == 0 || origin == 1) {
            bool url = origin == 1;
            if (s_qr_url != url) {
                s_qr_url = url;
                prepare_qr();
                return APP_REDRAW_PAGE;
            }
            return APP_REDRAW_NONE;
        }
        if (origin == 2) {
            if (s_mode == READ_PICO_TRANSFER_MODE_AP && s_status.state == READ_PICO_TRANSFER_ERROR &&
                !s_status.network_ready && start_hotspot_service()) return APP_REDRAW_PAGE;
            // 即使没有切页历史也先停服，取消尚未执行的启动请求。
            // Stop even without navigation history and cancel a queued start.
            if (!stop_upload_if_idle()) return APP_REDRAW_NONE;
            if (s_direct_entry) { ctx->request_return = true; return APP_REDRAW_NONE; }
            s_view = TRANSFER_METHODS;
            return APP_REDRAW_PAGE;
        }
    }
    if (s_pressed == old) return APP_REDRAW_NONE;
    render(ctx, ctx->fb);
    s_settle = false;
    s_area = control_rect(old >= 0 ? old : s_pressed);
    return APP_REDRAW_AREA;
}

static app_redraw_t on_key(app_ctx_t *ctx, int key) {
    if (s_status.state == READ_PICO_TRANSFER_UPLOADING) return APP_REDRAW_NONE;
    if (key == UI_KEY_2) return transfer_back(ctx);
    if(s_view==TRANSFER_NETWORKS&&!s_scan_pending&&!s_forget_confirm&&!usb_storage_active()){
        int next=(int)s_network_page+(key==UI_KEY_1?-1:1);
        if(next<0||(size_t)next*NETWORK_ROWS>=s_network_count)return APP_REDRAW_NONE;
        s_network_page=(size_t)next;return APP_REDRAW_PAGE;
    }
    return APP_REDRAW_NONE;
}
static app_redraw_t on_key_long(app_ctx_t *ctx, int key) {
    if (key != UI_KEY_2) return APP_REDRAW_NONE;
    if (s_first_setup_wifi) return transfer_back(ctx);
    if (s_usb_entry || usb_storage_active()) return stop_usb_for_navigation(ctx,true);
    if (s_status.state == READ_PICO_TRANSFER_UPLOADING ||
        (s_view == TRANSFER_HOME && !stop_upload_if_idle())) return APP_REDRAW_NONE;
    ui_nav_request(ctx,0);
    return APP_REDRAW_NONE;
}

static bool present(app_ctx_t* ctx, app_redraw_t redraw) {
    if (redraw != APP_REDRAW_AREA) return false;
    guard_draw_result(ctx->hl, update_display_area_with(ctx->hl, s_settle ? &E0470_WAVEFORM : &E0470_FOLLOW_WAVEFORM,
                      s_settle ? MODE_GL16 : MODE_DU, s_area));
    s_settle = false;
    return true;
}

static bool transfer_menu_handle_enabled(app_ctx_t* ctx) {
    (void)ctx;
    return false;
}

static bool prevent_idle_sleep(app_ctx_t *ctx){
    (void)ctx;
    // 传输页保持服务在线，避免等待电脑选择文件时断开。/ Keep transfer sessions available while the computer selects files.
    return !s_wifi_settings_only&&s_view==TRANSFER_HOME;
}
const app_desc_t app_transfer = {
    .on_media_lost = transfer_on_media_lost,
    .title = UI_MSG("文件传输"), .detail = UI_MSG("通过 WiFi、热点或 USB 传输文件"), .enter_full = false,
    .on_enter = on_enter, .on_exit = transfer_on_exit, .render = render, .present = present,
    .on_tick = on_tick, .on_gesture = on_gesture, .on_key = on_key, .on_key_long = on_key_long, .defer_middle_short = true, .owns_keys = true,
    .menu_handle_enabled = transfer_menu_handle_enabled,
    .prevent_idle_sleep = prevent_idle_sleep,
};
