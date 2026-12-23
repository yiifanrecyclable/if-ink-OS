/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 * 中文：累计阅读时长并把最近的记录归档至 TF 卡，兼容旧版的 rp_ticket 数据格式。
 * English: Accumulate reading time and archive recent counts to the card, retaining the rp_ticket storage format.
 */
#include "book_reading_stats.h"
#include "reading_history_store.h"
#include <string.h>
#include <time.h>
#include "nvs.h"
#include "record_store.h"
#include "read_pico_pmu.h"
#include "settings.h"

#define READING_STATS_MAGIC UINT32_C(0x52505431)
typedef struct {
    uint32_t magic, day;
    uint64_t total_seconds, today_seconds;
    uint32_t total_turns, today_turns;
} reading_stats_t;
#define READING_HEAT_MAGIC UINT32_C(0x52504831)
typedef struct {
    uint32_t magic;
    uint32_t day[30];
    uint32_t seconds[30];
} reading_heat_t;
uint32_t book_reading_local_day(void) {
    time_t now = time(NULL);
    if (now < 1704067200) {
        const pmu_snapshot_t *pmu = read_pico_pmu_get();
        if (pmu && pmu->time_synced && pmu->unix_sec >= 1704067200) now = pmu->unix_sec;
    }
    if (now < 1704067200) return 0;
    return app_zone_day(app_settings_time_zone(), now);
}
static void stats_load(reading_stats_t *out) {
    memset(out, 0, sizeof(*out));
    records_handle_t h;
    if (records_open("rp_ticket", NVS_READONLY, &h) != ESP_OK) return;
    size_t len = sizeof(*out);
    esp_err_t err = records_get_blob(h, "stats", out, &len);
    records_close(h);
    if (err != ESP_OK || len != sizeof(*out) || out->magic != READING_STATS_MAGIC) memset(out, 0, sizeof(*out));
}
// 内部存储写满时，仍允许日记录独立落到TF；失败则让调用方保留待存秒数。
// Keep daily history writable on SD when NVS is full; retain pending seconds if both stores fail.
static esp_err_t record_daily_fallback(uint32_t day,uint32_t seconds,esp_err_t error) {
    if(!day||!seconds)return error;
    uint32_t old=reading_history_read(day);
    uint32_t next=UINT32_MAX-old<seconds?UINT32_MAX:old+seconds;
    return reading_history_merge(day,next)?ESP_OK:error;
}
esp_err_t book_reading_record(uint32_t seconds, uint32_t turns) {
    if (!seconds && !turns) return ESP_OK;
    reading_stats_t stats; stats_load(&stats);
    stats.magic = READING_STATS_MAGIC;
    uint32_t day = book_reading_local_day();
    static uint32_t archive_day;
    if(day&&archive_day!=day){book_reading_archive_days();archive_day=day;}
    if (day && stats.day != day) { stats.day = day; stats.today_seconds = 0; stats.today_turns = 0; }
    stats.total_seconds += seconds;
    stats.total_turns += turns;
    if (day) { stats.today_seconds += seconds; stats.today_turns += turns; }
    uint32_t daily_total=0;
    records_handle_t h;
    esp_err_t err = records_open("rp_ticket", NVS_READWRITE, &h);
    if (err != ESP_OK) return record_daily_fallback(day,seconds,err);
    err = records_set_blob(h, "stats", &stats, sizeof(stats));
    if (err == ESP_OK && day && seconds) {
        reading_heat_t heat = {0};
        size_t len = sizeof(heat);
        if (records_get_blob(h, "heatmap", &heat, &len) != ESP_OK ||
            len != sizeof(heat) || heat.magic != READING_HEAT_MAGIC) {
            memset(&heat, 0, sizeof(heat));
            heat.magic = READING_HEAT_MAGIC;
        }
        unsigned slot = day % 30;
        if (heat.day[slot] != day) { heat.day[slot] = day; heat.seconds[slot] = 0; }
        uint32_t old = heat.seconds[slot], archived=reading_history_read(day);
        if(archived>old)old=archived;
        heat.seconds[slot] = UINT32_MAX - old < seconds ? UINT32_MAX : old + seconds;
        daily_total=heat.seconds[slot];
        err = records_set_blob(h, "heatmap", &heat, sizeof(heat));
    }
    if (err == ESP_OK) err = records_commit(h);
    records_close(h);
    // 先确认内容记录，再将30天窗口幂等归档至日记录。/ Confirm content records before idempotently archiving the 30-day window into daily history.
    if(err==ESP_OK&&day&&daily_total)(void)reading_history_merge(day,daily_total);
    return err==ESP_OK?ESP_OK:record_daily_fallback(day,seconds,err);
}
bool book_reading_archive_days(void) {
    records_handle_t h;if(records_open("rp_ticket",NVS_READONLY,&h)!=ESP_OK)return true;
    reading_heat_t heat={0};size_t len=sizeof(heat);
    esp_err_t err=records_get_blob(h,"heatmap",&heat,&len);records_close(h);
    if(err!=ESP_OK||len!=sizeof(heat)||heat.magic!=READING_HEAT_MAGIC)return true;
    bool ok=true;
    for(unsigned i=0;i<30;++i)if(heat.day[i]&&heat.seconds[i]&&!reading_history_merge(heat.day[i],heat.seconds[i]))ok=false;
    return ok;
}
bool book_reading_recent_days(uint32_t seconds[30], uint32_t *end_day) {
    if (end_day) *end_day = 0;
    if (!seconds) return false;
    memset(seconds, 0, 30 * sizeof(*seconds));
    uint32_t today = book_reading_local_day();
    if (end_day) *end_day = today;
    if (!today) return false;
    reading_history_range(today-29,30,seconds);
    records_handle_t h;
    reading_heat_t heat = {0};
    size_t len = sizeof(heat);
    if(records_open("rp_ticket",NVS_READONLY,&h)==ESP_OK){
        esp_err_t err=records_get_blob(h,"heatmap",&heat,&len);records_close(h);
        if(err!=ESP_OK||len!=sizeof(heat)||heat.magic!=READING_HEAT_MAGIC)memset(&heat,0,sizeof(heat));
    }
    for (unsigned i = 0; i < 30; ++i) {
        uint32_t day = today - (29 - i);
        unsigned slot = day % 30;
        if (heat.day[slot] == day && heat.seconds[slot]>seconds[i]) seconds[i] = heat.seconds[slot];
    }
    return true;
}
