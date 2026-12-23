/* SPDX-License-Identifier: Apache-2.0 */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "book_reading_stats.h"
#include "reading_history_store.h"
#include "record_store_media.h"
#include "nvs.h"
#include "read_pico_pmu.h"
#include "settings.h"
static app_time_zone_t zone = APP_ZONE_BEIJING;
app_time_zone_t app_settings_time_zone(void) { return zone; }
static time_t now;
time_t history_test_time(time_t *out){if(out)*out=now;return now;}
const pmu_snapshot_t *read_pico_pmu_get(void){return NULL;}
static void at(uint32_t day){now=(time_t)((uint64_t)day*86400-8*3600+12*3600);}
int main(void){
    const uint32_t jan1=20454; /* 2026-01-01 */
    at(jan1);
    assert(!reading_history_merge(1,123));assert(!reading_history_merge(jan1,0));
    nvs_handle_t h;assert(nvs_open("rp_ticket",NVS_READWRITE,&h)==ESP_OK);
    uint32_t heat[61]={0x52504831};unsigned slot=(jan1-1)%30;
    heat[1+slot]=jan1-1;heat[31+slot]=1200;
    assert(nvs_set_blob(h,"heatmap",heat,sizeof(heat))==ESP_OK);nvs_close(h);
    record_store_media(true);
    book_reading_archive_days();assert(reading_history_read(jan1-1)==1200);
    assert(reading_history_first(jan1)==jan1-1);
    assert(book_reading_record(60,1)==ESP_OK);assert(book_reading_record(70,1)==ESP_OK);
    assert(reading_history_read(jan1)==130);
    for(uint32_t day=jan1+1;day<=jan1+65;++day){at(day);assert(book_reading_record(30,1)==ESP_OK);}
    assert(reading_history_read(jan1)==130); /* Older than 30 days remains archived. */
    uint32_t recent[30],end;assert(book_reading_recent_days(recent,&end)&&end==jan1+65);
    assert(recent[0]==30&&recent[29]==30);
    char *card=strdup(getenv("PICO_SIM_CARD_ROOT"));assert(card);
    setenv("PICO_SIM_CARD_ROOT","missing-card",1);
    record_store_media(false);
    assert(book_reading_record(90,0)!=ESP_OK); /* Keep pending time in the caller while the card is absent. */
    setenv("PICO_SIM_CARD_ROOT",card,1);free(card);
    record_store_media(true);
    assert(book_reading_record(90,0)==ESP_OK);
    book_reading_archive_days();assert(reading_history_read(jan1+65)==120);
    assert(reading_history_merge(jan1+65,40));assert(reading_history_read(jan1+65)==120);
    /* Tear the newer 120-second copy; the earlier 30-second copy survives. */
    FILE *f=fopen("/sdcard/.readpico/reading/2026.bin","r+b");assert(f);
    long offset=65*32+16+12;assert(!fseek(f,offset,SEEK_SET));uint32_t bad=0;
    assert(fwrite(&bad,1,4,f)==4);assert(!fclose(f));
    assert(reading_history_read(jan1+65)==30);
    book_reading_archive_days();assert(reading_history_read(jan1+65)==120);
    const uint32_t leapday=19782;
    assert(reading_history_merge(leapday,42));assert(reading_history_read(leapday)==42);
    assert(reading_history_first(jan1)==leapday);
    assert(!reading_history_first(19723));
    uint32_t range[3];reading_history_range(jan1-1,3,range);
    assert(range[0]==1200&&range[1]==130&&range[2]==30);
    uint32_t batched[34];reading_history_range(jan1-2,34,batched);
    for(unsigned i=0;i<34;++i)assert(batched[i]==reading_history_read(jan1-2+i));
    // A short final slot pair must retain its complete first record.
    uint32_t tail[4];reading_history_range(jan1+64,4,tail);
    assert(tail[0]==30&&tail[1]==120&&!tail[2]&&!tail[3]);
    /* A settings reset retains the card-backed Home heatmap. */
    assert(nvs_open("rp_ticket",NVS_READWRITE,&h)==ESP_OK);assert(nvs_erase_key(h,"heatmap")==ESP_OK);nvs_close(h);
    assert(book_reading_recent_days(recent,&end)&&recent[29]==120&&recent[0]==30);
    assert(reading_history_merge(23011,99)); /* 2033-01-01; no fixed retention window. */
    assert(reading_history_read(23011)==99&&reading_history_first(23011)==leapday);
    /* NVS namespace unavailable: card history still advances and survives recovery. */
    at(jan1+66);
    assert(!rename("build/simulator/nvs/rp_ticket","build/simulator/nvs/rp_ticket-old"));
    FILE *blocked=fopen("build/simulator/nvs/rp_ticket","wb");assert(blocked);fclose(blocked);
    assert(book_reading_record(61,1)==ESP_OK);
    assert(book_reading_record(62,1)==ESP_OK);
    assert(reading_history_read(jan1+66)==123);
    assert(book_reading_recent_days(recent,&end)&&recent[29]==123);
    setenv("PICO_SIM_CARD_ROOT","missing-card",1);
    record_store_media(false);
    assert(book_reading_record(63,1)!=ESP_OK);
    setenv("PICO_SIM_CARD_ROOT",getenv("HISTORY_TEST_CARD"),1);
    assert(!remove("build/simulator/nvs/rp_ticket"));
    assert(!rename("build/simulator/nvs/rp_ticket-old","build/simulator/nvs/rp_ticket"));
    record_store_media(true);
    assert(book_reading_record(64,1)==ESP_OK);
    assert(reading_history_read(jan1+66)==187);
    /* The same instant crosses midnight under Beijing but remains on the previous day in UTC. */
    const uint32_t old_day = jan1 + 66;
    now = (time_t)(old_day + 1) * 86400 - 3600;
    assert(book_reading_local_day() == old_day + 1);
    assert(book_reading_record(17,1)==ESP_OK);
    assert(app_zone_make_fixed(0, &zone));
    assert(book_reading_recent_days(recent,&end)&&end==old_day&&recent[29]==187);
    assert(book_reading_record(19,1)==ESP_OK&&reading_history_read(old_day)==206);
    zone = APP_ZONE_BEIJING;
    assert(book_reading_recent_days(recent,&end)&&end==old_day+1&&recent[29]==17&&recent[28]==206);
    puts("reading history storage: migration, accumulation, 30-day rollover, missing card recovery, torn-copy recovery, leap year and multi-year retention OK");
    return 0;
}
