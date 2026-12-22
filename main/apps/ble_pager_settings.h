/* SPDX-License-Identifier: Apache-2.0 */
#pragma once

enum { BLE_PAGER_ROWS = 4 };
static read_pico_ble_pager_device_t s_ble_devices[READ_PICO_BLE_PAGER_MAX_DEVICES];
static size_t s_ble_count;
static int s_ble_page;
static uint32_t s_ble_revision;
static int64_t s_ble_drawn_at;
static esp_err_t s_ble_action_error;

static EpdRect ble_pager_row(int y, int height) {
    return (EpdRect){36, UI_PAGE_Y(y), 612, height};
}

static EpdRect ble_pager_device_row(int row) { return ble_pager_row(552 + 98 * row, 98); }
static int ble_pager_pages(void) { return s_ble_count ? (int)((s_ble_count+BLE_PAGER_ROWS-1)/BLE_PAGER_ROWS) : 1; }

static EpdRect ble_pager_action(int column) {
    return (EpdRect){36 + 318*column, UI_PAGE_Y(438), 294, 76};
}

static EpdRect ble_key_row(unsigned slot) { return ble_pager_row(554+80*(slot-1),72); }
static EpdRect ble_key_reset(void) { return (EpdRect){157,UI_PAGE_Y(885),370,70}; }

static void draw_ble_keymap(uint8_t *fb,const read_pico_ble_pager_status_t *status) {
    for (unsigned i = 0; i < 3; ++i) {
        const char *actions[] = {UI_MSG("上一页"),UI_MSG("阅读面板"),UI_MSG("下一页")};
        EpdRect row = ble_key_row(i+1);
        char label[80];
        ui_snprintf(label,sizeof(label),"KEY%u  %s",i+1,ui_message(actions[i]));
        ui_text_vc(fb,48,row.y+row.height/2,UI_TEXT_BODY,label,EPD_DRAW_ALIGN_LEFT,false);
        const char *value = status->learning == i+1 ? UI_MSG("等待按键…") :
                           status->keymap[i] ? UI_MSG("已绑定") : UI_MSG("默认");
        ui_text_vc(fb,636,row.y+row.height/2,UI_TEXT_CAPTION,value,EPD_DRAW_ALIGN_RIGHT,false);
        ui_hairline(fb,row.y+row.height,36,612,UI_GRAY_ITEM_LINE);
    }
    char hint[120];
    if (status->learning) ui_snprintf(hint,sizeof(hint),"%s",ui_message(UI_MSG("请按一下翻页器上的按键")));
    else if (status->last_key) ui_snprintf(hint,sizeof(hint),ui_message(UI_MSG("最近识别按键 %04X:%04X")),
                                        (unsigned)(status->last_key >> 16),(unsigned)(status->last_key & 0xffff));
    else if (status->input_reports) ui_snprintf(hint,sizeof(hint),"%s",ui_message(UI_MSG("已收到报告，暂无可识别的按键")));
    else ui_snprintf(hint,sizeof(hint),"%s",ui_message(UI_MSG("点选一项后按翻页器按键")));
    int px = ui_text_fit_px(UI_TEXT_CAPTION,hint,612,44);
    ui_text_fixed_vc(fb,342,UI_PAGE_Y(829),px,hint,EPD_DRAW_ALIGN_CENTER,false);
    ui_draw_button(fb,ble_key_reset(),UI_MSG("恢复默认键位"),false);
}

static void ble_pager_draw(uint8_t *fb) {
    read_pico_ble_pager_status_t status;
    read_pico_ble_pager_get_status(&status);
    s_ble_count = read_pico_ble_pager_get_devices(s_ble_devices, READ_PICO_BLE_PAGER_MAX_DEVICES);
    if (s_ble_page >= ble_pager_pages()) s_ble_page = ble_pager_pages()-1;
    s_ble_revision = status.revision;
    back_header(fb, UI_MSG("蓝牙翻页器"));

    EpdRect enable = ble_pager_row(176, 82);
    EpdRect swap = ble_pager_row(266, 82);
    ui_text_vc(fb, 48, enable.y+enable.height/2, UI_TEXT_BODY, UI_MSG("启用蓝牙翻页"), EPD_DRAW_ALIGN_LEFT, false);
    ui_text_vc(fb, 636, enable.y+enable.height/2, UI_TEXT_BODY,
               status.enabled ? UI_MSG("开启") : UI_MSG("关闭"), EPD_DRAW_ALIGN_RIGHT, false);
    ui_hairline(fb, enable.y+enable.height, 36, 612, UI_GRAY_ITEM_LINE);
    ui_text_vc(fb,48,swap.y+swap.height/2,UI_TEXT_BODY,UI_MSG("交换翻页方向"),EPD_DRAW_ALIGN_LEFT,false);
    ui_text_vc(fb,636,swap.y+swap.height/2,UI_TEXT_BODY,
               status.reversed ? UI_MSG("开启") : UI_MSG("关闭"), EPD_DRAW_ALIGN_RIGHT,false);
    ui_hairline(fb,swap.y+swap.height,36,612,UI_GRAY_ITEM_LINE);

    const char *hint = !status.enabled ? UI_MSG("蓝牙翻页已关闭") :
        status.connecting ? UI_MSG("正在配对或连接…") : status.scanning ? UI_MSG("正在搜索翻页器…") :
        status.connected ? UI_MSG("已连接") : !status.ready ? UI_MSG("正在启动蓝牙…") :
        status.remembered ? UI_MSG("未连接") : UI_MSG("请先让翻页器进入配对模式");
    char status_line[144];
    if (s_ble_action_error || status.error)
        ui_snprintf(status_line, sizeof(status_line), UI_MSG("蓝牙操作失败（%d）"),
                    s_ble_action_error ? (int)s_ble_action_error : (int)status.error);
    else if (status.name[0] && (status.connected || status.remembered))
        ui_snprintf(status_line,sizeof(status_line),"%s  %s",ui_message(hint),status.name);
    else ui_snprintf(status_line,sizeof(status_line),"%s",ui_message(hint));
    int px = ui_text_fit_px(UI_TEXT_CAPTION,status_line,612,50);
    fit_value(status_line,612);
    ui_text_fixed_vc(fb,342,UI_PAGE_Y(391),px,status_line,EPD_DRAW_ALIGN_CENTER,false);

    if (status.enabled && status.ready && !status.connecting && !status.scanning) {
        if (status.remembered || status.connected) {
            ui_draw_button(fb, ble_pager_action(0), status.connected ? UI_MSG("断开连接") : UI_MSG("重新连接"),false);
            if (status.remembered) ui_draw_button(fb,ble_pager_action(1),UI_MSG("忘记设备"),false);
        } else ui_draw_button(fb,ble_pager_action(0),UI_MSG("搜索翻页器"),false);
    }
    if (status.enabled && status.connected) draw_ble_keymap(fb,&status);

    if (status.enabled && !status.remembered && !status.connected && !status.connecting) {
        for (int row = 0; row < BLE_PAGER_ROWS; ++row) {
            size_t slot = (size_t)(s_ble_page*BLE_PAGER_ROWS+row);
            if (slot >= s_ble_count) break;
            EpdRect box = ble_pager_device_row(row);
            char name[READ_PICO_BLE_PAGER_NAME_SIZE];
            strlcpy(name,s_ble_devices[slot].name,sizeof(name));
            int name_px = ui_text_fit_px(UI_TEXT_BODY,name,432,box.height-12);
            ui_text_fixed_vc(fb,48,box.y+box.height/2,name_px,name,EPD_DRAW_ALIGN_LEFT,false);
            char addr[16];
            snprintf(addr,sizeof(addr),"%02X:%02X:%02X",s_ble_devices[slot].address[2],
                     s_ble_devices[slot].address[1],s_ble_devices[slot].address[0]);
            ui_text_vc(fb,636,box.y+box.height/2,UI_TEXT_CAPTION,addr,EPD_DRAW_ALIGN_RIGHT,false);
            ui_hairline(fb,box.y+box.height,36,612,UI_GRAY_ITEM_LINE);
        }
        if (ble_pager_pages() > 1) ui_nav_draw_pager(fb,(int)s_ble_count,UI_MSG("台"),s_ble_page,ble_pager_pages());
    }
    ui_nav_draw(fb,3);
}

static app_redraw_t ble_pager_turn(int direction) {
    int page = s_ble_page + direction;
    if (page < 0 || page >= ble_pager_pages()) return APP_REDRAW_NONE;
    s_ble_page = page;
    return APP_REDRAW_PAGE;
}

static app_redraw_t ble_pager_gesture(app_ctx_t *ctx,const ui_gesture_event_t *event) {
    if (event->type != UI_GESTURE_TAP) return APP_REDRAW_NONE;
    if (settings_close_hit(event)) { read_pico_ble_pager_learn_key(0); s_page = SETTINGS_MAIN; return APP_REDRAW_PAGE; }
    int tab = ui_nav_hit(event->x,event->y);
    if (tab >= 0 && tab != 3 && tab == ui_nav_hit(event->x0,event->y0)) {
        read_pico_ble_pager_learn_key(0);
        ui_nav_request(ctx,tab);
        return APP_REDRAW_NONE;
    }

    read_pico_ble_pager_status_t status;
    read_pico_ble_pager_get_status(&status);
    if (status.enabled && status.connected) {
        for (unsigned slot = 1; slot <= 3; ++slot) {
            if (!settings_tapped(ble_key_row(slot),event)) continue;
            read_pico_ble_pager_learn_key(status.learning == slot ? 0 : slot);
            return APP_REDRAW_PAGE;
        }
        if (settings_tapped(ble_key_reset(),event)) {
            s_ble_action_error = read_pico_ble_pager_reset_keys();
            return APP_REDRAW_PAGE;
        }
    }
    if (settings_tapped(ble_pager_row(176,82),event))
        s_ble_action_error = read_pico_ble_pager_set_enabled(!status.enabled);
    else if (settings_tapped(ble_pager_row(266,82),event))
        s_ble_action_error = read_pico_ble_pager_set_reversed(!status.reversed);
    else {
        if (!status.enabled || !status.ready || status.connecting) return APP_REDRAW_NONE;
        if (!status.scanning && settings_tapped(ble_pager_action(0),event)) {
            if (status.connected) s_ble_action_error = read_pico_ble_pager_disconnect();
            else if (status.remembered) s_ble_action_error = read_pico_ble_pager_reconnect();
            else { s_ble_page = 0; s_ble_action_error = read_pico_ble_pager_scan(); }
        } else if (!status.scanning && status.remembered && settings_tapped(ble_pager_action(1),event)) {
            s_ble_action_error = read_pico_ble_pager_forget();
        } else if (!status.connected && !status.remembered) {
            for (int direction = -1; direction <= 1; direction += 2)
                if (settings_tapped(ui_nav_pager_rect(direction),event)) return ble_pager_turn(direction);
            for (int row = 0; row < BLE_PAGER_ROWS; ++row) {
                size_t slot = (size_t)(s_ble_page*BLE_PAGER_ROWS+row);
                if (slot >= s_ble_count) break;
                if (settings_tapped(ble_pager_device_row(row),event)) {
                    s_ble_action_error = read_pico_ble_pager_connect(&s_ble_devices[slot]);
                    return APP_REDRAW_PAGE;
                }
            }
            return APP_REDRAW_NONE;
        } else return APP_REDRAW_NONE;
    }
    return APP_REDRAW_PAGE;
}

static app_redraw_t ble_pager_tick(const app_ctx_t *ctx) {
    if (ctx->consumed || (ctx->touch && ctx->touch->touched) || ctx->now_ms-s_ble_drawn_at < 500) return APP_REDRAW_NONE;
    read_pico_ble_pager_status_t status;
    read_pico_ble_pager_get_status(&status);
    if (status.revision == s_ble_revision) return APP_REDRAW_NONE;
    s_ble_action_error = ESP_OK;
    s_ble_drawn_at = ctx->now_ms;
    return APP_REDRAW_PAGE;
}
