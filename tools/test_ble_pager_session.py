#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Run the actual pager input and power boundaries with deterministic queues and time."""
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
BACKEND = ROOT / "components/read_pico_ble_pager/read_pico_ble_pager.c"
READER = ROOT / "main/apps/app_book.c"


def function(source, name):
    code = source.read_text()
    match = re.search(r"^(?:static )?\w+ " + name + r"\([^;]*?\)\s*\{", code, re.M)
    assert match, name
    end, depth = match.end(), 1
    while depth:
        depth += (code[end] == "{") - (code[end] == "}")
        end += 1
    return code[match.start():end]


fixture = r"""
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include "pager_hid.h"
#define ESP_OK 0
#define ESP_ERR_INVALID_STATE 2
#define pdTRUE 1
#define CMD_WAKE 1
#define CMD_PAUSE 2
#define PAGER_EVENT_COUNT 8
#define ESP_LOGW(...) ((void)0)
typedef int esp_err_t;
typedef struct {int kind;} command_t;
typedef struct {int8_t direction;int64_t timestamp;} page_event_t;
typedef struct {bool enabled,reversed;uint32_t keymap[3];} read_pico_ble_pager_status_t;
static atomic_bool s_stack_started, s_stopping, s_pause_pending, s_paused = true;
static atomic_uint s_input_epoch;
static atomic_uchar s_learning;
static bool s_worker_started,s_worker_starting,can_stop;
static unsigned s_submitters,pauses,starts;
static int64_t now;
static int s_lock,s_event_lock;
static page_event_t s_events[PAGER_EVENT_COUNT];
static unsigned s_event_head,s_event_count;
static read_pico_ble_pager_status_t fake_status;
#define s_status fake_status
static unsigned saved_keymaps;
static void store_keymap(const uint32_t keys[3]){++saved_keymaps;memcpy(s_status.keymap,keys,sizeof(s_status.keymap));}

#define portENTER_CRITICAL(lock) do {(void)(lock);} while(0)
#define portEXIT_CRITICAL(lock) do {(void)(lock);} while(0)
static int64_t esp_timer_get_time(void){return now;}
static void vTaskDelay(int ticks){
    now += ticks*10000;
    if(can_stop&&s_stopping){
        s_stack_started=s_stopping=false;
        s_pause_pending=false;
    }
}
static esp_err_t send_command(command_t command){
    if(command.kind==CMD_PAUSE){assert(s_paused);++pauses;s_stopping=true;}
    else{assert(command.kind==CMD_WAKE&&!s_paused);++starts;s_stack_started=true;}
    return ESP_OK;
}
static void read_pico_ble_pager_get_status(read_pico_ble_pager_status_t *status){*status=fake_status;}
typedef enum {APP_REDRAW_NONE,APP_REDRAW_PAGE} app_redraw_t;
typedef struct {int unused;} app_ctx_t;
static struct {bool open;} s_dictionary;
static struct {bool active;} s_reader_multi;
static int s_reader_slider=-1;
static bool body,s_note_card,s_progress_drag;
enum {UI_KEY_1,UI_KEY_2,UI_KEY_3};
static int turns,last_key;
static bool app_book_reader_body_visible(void){return body;}
static app_redraw_t on_key(app_ctx_t *ctx,int key){assert(ctx);++turns;last_key=key;return APP_REDRAW_PAGE;}
"""
fixture += "\n".join(function(BACKEND, n) for n in (
    "queue_page", "handle_input", "stack_stopped", "read_pico_ble_pager_input_enable", "read_pico_ble_pager_set_active",
    "read_pico_ble_pager_quiesce", "read_pico_ble_pager_poll_event"))
fixture += "\n".join(function(READER, n) for n in ("app_book_bluetooth_page_ready", "app_book_bluetooth_turn"))
fixture += r"""
int main(void) {
    assert(read_pico_ble_pager_quiesce()&&!pauses);
    assert(read_pico_ble_pager_set_active(true)==ESP_OK&&!starts);
    assert(read_pico_ble_pager_set_active(false)==ESP_OK&&!pauses);
    fake_status.enabled=true;
    assert(read_pico_ble_pager_set_active(true)==ESP_OK&&starts==1);
    read_pico_ble_pager_input_enable(true);
    uint32_t first=s_input_epoch;
    read_pico_ble_pager_input_enable(true);
    assert(s_input_epoch==first);
    for(unsigned i=0;i<PAGER_EVENT_COUNT;++i)queue_page(1,first,now);
    assert(s_event_count==PAGER_EVENT_COUNT);
    read_pico_ble_pager_input_enable(false);
    read_pico_ble_pager_input_enable(true);
    queue_page(1,first,now);
    assert(!s_event_count && read_pico_ble_pager_poll_event()==0);
    queue_page(-1,s_input_epoch,now);
    queue_page(1,s_input_epoch,now);
    assert(read_pico_ble_pager_poll_event()==-1&&read_pico_ble_pager_poll_event()==1);
    queue_page(-1,s_input_epoch,now);
    now+=1500001;
    assert(read_pico_ble_pager_poll_event()==0);
    queue_page(-1,s_input_epoch,now);
    assert(!read_pico_ble_pager_quiesce()&&pauses==1&&s_paused&&s_stack_started);
    assert(read_pico_ble_pager_set_active(true)==ESP_ERR_INVALID_STATE&&starts==1);
    assert(read_pico_ble_pager_poll_event()==0);
    can_stop=true;
    assert(read_pico_ble_pager_quiesce()&&pauses==1&&!s_stack_started);
    assert(read_pico_ble_pager_set_active(true)==ESP_OK&&starts==2);
    read_pico_ble_pager_input_enable(true);
    assert(read_pico_ble_pager_poll_event()==0);

    app_ctx_t ctx={0};
    assert(app_book_bluetooth_turn(&ctx,1)==APP_REDRAW_NONE);
    body=true;
    s_dictionary.open=true;assert(app_book_bluetooth_turn(&ctx,1)==APP_REDRAW_NONE);s_dictionary.open=false;
    s_note_card=true;assert(app_book_bluetooth_turn(&ctx,1)==APP_REDRAW_NONE);s_note_card=false;
    s_progress_drag=true;assert(app_book_bluetooth_turn(&ctx,1)==APP_REDRAW_NONE);s_progress_drag=false;
    s_reader_slider=0;assert(app_book_bluetooth_turn(&ctx,1)==APP_REDRAW_NONE);s_reader_slider=-1;
    s_reader_multi.active=true;assert(app_book_bluetooth_turn(&ctx,1)==APP_REDRAW_NONE);s_reader_multi.active=false;
    assert(!turns&&app_book_bluetooth_turn(&ctx,0)==APP_REDRAW_NONE);
    assert(app_book_bluetooth_turn(&ctx,1)==APP_REDRAW_PAGE&&turns==1&&last_key==UI_KEY_3);
    assert(app_book_bluetooth_turn(&ctx,-1)==APP_REDRAW_PAGE&&turns==2&&last_key==UI_KEY_1);
    assert(app_book_bluetooth_turn(&ctx,2)==APP_REDRAW_PAGE&&turns==3&&last_key==UI_KEY_2);
    uint32_t mute=PAGER_HID_KEY(12,0xe2), volume_up=PAGER_HID_KEY(12,0xe9);
    handle_input(volume_up,s_input_epoch);
    assert(read_pico_ble_pager_poll_event()==1);
    fake_status.reversed=true;
    handle_input(volume_up,s_input_epoch);
    assert(read_pico_ble_pager_poll_event()==-1);
    handle_input(mute,s_input_epoch);
    assert(read_pico_ble_pager_poll_event()==0);
    read_pico_ble_pager_input_enable(false);
    s_learning=2;
    handle_input(mute,s_input_epoch);
    assert(!s_learning&&saved_keymaps==1&&s_status.keymap[1]==mute&&!read_pico_ble_pager_poll_event());
    read_pico_ble_pager_input_enable(true);
    handle_input(mute,s_input_epoch);
    assert(read_pico_ble_pager_poll_event()==2);
    s_learning=3;
    handle_input(mute,s_input_epoch);
    assert(!s_status.keymap[1]&&s_status.keymap[2]==mute&&!read_pico_ble_pager_poll_event());
    handle_input(mute,s_input_epoch);
    assert(read_pico_ble_pager_poll_event()==1);
    puts("PASS: radio lifetimes, stale events, exact reader keys, learn-and-consume, remapping and default reversal");
}
"""

with tempfile.TemporaryDirectory(prefix="ble-pager-session-") as tmp:
    source = Path(tmp) / "session.c"
    binary = source.with_suffix("")
    source.write_text(fixture)
    subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined",
                    "-I", str(BACKEND.parent), str(source), str(BACKEND.parent / "pager_hid.c"),
                    "-o", str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
