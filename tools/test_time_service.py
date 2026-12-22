#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exercise production clock ownership and polling with fake Wi-Fi, SNTP and PMU."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / "main/time_service.c").read_text()
source = source[source.index("typedef enum { CLOCK_IDLE"):]
harness = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdatomic.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>
typedef int esp_err_t;
enum { ESP_OK, ESP_FAIL, ESP_ERR_INVALID_STATE, ESP_ERR_INVALID_RESPONSE,
       ESP_ERR_TIMEOUT, ESP_ERR_NOT_FINISHED, ESP_ERR_NOT_FOUND };
enum { READ_PICO_TRANSFER_STOPPED, STARTING, READY, READ_PICO_TRANSFER_ERROR,
       READ_PICO_TRANSFER_UPLOADING, READ_PICO_TRANSFER_MODE_STA, PMU_CMD_TIME_GET };
enum { NVS_READONLY, NVS_READWRITE, OPLOG_CLOCK };
typedef struct { int mode, state, last_error; bool network_ready; } read_pico_transfer_status_t;
typedef struct { int mode; bool network_only, try_saved_without_scan; } read_pico_transfer_cfg_t;
typedef struct { bool busy; } cloud_status_t, if_update_status_t;
typedef struct { bool time_synced; uint32_t unix_sec; } pmu_snapshot_t;
typedef int nvs_handle_t, esp_sntp_config_t;
static read_pico_transfer_status_t wifi;
static bool cloud, ota, has_saved = true, pmu_fails, ntp_reply, ntp_active;
static uint32_t stored, stored_attempt;
static unsigned connects, stops, ntp_opens, ntp_closes, pmu_writes;
static time_t wall = 1787000000;
static pmu_snapshot_t pmu;
static time_t wall_time(time_t *out) { if (out) *out=wall; return wall; }
static int wall_get(struct timeval *tv, void *unused) { (void)unused; *tv=(struct timeval){wall,0}; return 0; }
static int wall_set(const struct timeval *tv, const void *unused) { (void)unused; wall=tv->tv_sec; return 0; }
#define time wall_time
#define gettimeofday wall_get
#define settimeofday wall_set
static int nvs_open(const char *name,int mode,nvs_handle_t *h){(void)name;(void)mode;*h=1;return ESP_OK;}
static int nvs_get_u32(int h,const char *key,uint32_t *value){(void)h;*value=!strcmp(key,"last_try")?stored_attempt:stored;return ESP_OK;}
static int nvs_set_u32(int h,const char *key,uint32_t value){(void)h;if(!strcmp(key,"last_try"))stored_attempt=value;else stored=value;return ESP_OK;}
static int nvs_commit(int h){(void)h;return ESP_OK;}
static void nvs_close(int h){(void)h;}
static void operation_log_event(int a,int b,int c,int d,int e,int f){(void)a;(void)b;(void)c;(void)d;(void)e;(void)f;}
static void cloud_get_status(cloud_status_t *out){out->busy=cloud;}
static void if_update_get_status(if_update_status_t *out){out->busy=ota;}
static void read_pico_transfer_get_status(read_pico_transfer_status_t *out){*out=wifi;}
static int read_pico_transfer_get_saved_wifi(char ssid[33],bool *saved){ssid[0]=0;*saved=has_saved;return ESP_OK;}
static int read_pico_transfer_start(const read_pico_transfer_cfg_t *cfg){
    assert(cfg->network_only&&cfg->try_saved_without_scan&&cfg->mode==READ_PICO_TRANSFER_MODE_STA&&wifi.state==0);
    ++connects;
    if(!has_saved)return ESP_ERR_NOT_FOUND;
    wifi=(read_pico_transfer_status_t){.mode=cfg->mode,.state=STARTING};
    return ESP_OK;
}
static bool read_pico_transfer_try_stop_if_idle(void){++stops;wifi=(read_pico_transfer_status_t){0};return true;}
#define ESP_NETIF_SNTP_DEFAULT_CONFIG(name) 0
static int esp_netif_sntp_init(const esp_sntp_config_t *cfg){(void)cfg;assert(!ntp_active);ntp_active=true;++ntp_opens;return ESP_OK;}
static void esp_netif_sntp_deinit(void){assert(ntp_active);ntp_active=false;++ntp_closes;}
static int esp_netif_sntp_sync_wait(int delay){assert(!delay&&ntp_active);return ntp_reply?ESP_OK:ESP_ERR_TIMEOUT;}
static int read_pico_transfer_sync_time_online(uint32_t *utc){
    assert(!ntp_active&&wifi.network_ready);
    *utc=0;
    if(!ntp_reply)return ESP_ERR_TIMEOUT;
    wall=1900000000;*utc=(uint32_t)wall;
    return ESP_OK;
}
static int app_sync_time_to_pmu(void){++pmu_writes;if(pmu_fails)return ESP_FAIL;pmu=(pmu_snapshot_t){true,wall};return ESP_OK;}
static int read_pico_pmu_cmd(int cmd,const void *data,int size){assert(cmd==PMU_CMD_TIME_GET&&!data&&!size);return ESP_OK;}
static const pmu_snapshot_t *read_pico_pmu_get(void){return &pmu;}
'''
checks = r'''
int main(void) {
    uint32_t received;
    has_saved=false;
    app_time_service_poll(0,true);
    app_time_service_poll(20000,true);
    assert(!connects&&!ntp_opens);
    has_saved=true;
    assert(app_time_service_manual_begin(21000)==ESP_OK&&connects==1);
    assert(app_time_service_manual_poll(22000,&received)==ESP_ERR_NOT_FINISHED&&!ntp_opens);
    app_time_service_poll(22000,false);
    wifi.network_ready=true;wifi.state=READY;
    assert(app_time_service_manual_poll(22500,&received)==ESP_ERR_NOT_FINISHED&&ntp_opens==1);
    ntp_reply=true;wall+=75;
    assert(app_time_service_manual_poll(23000,&received)==ESP_OK);
    assert(received==wall&&stored==wall&&app_time_service_last_sync()==wall&&pmu.unix_sec==wall);
    assert(stops==1&&ntp_closes==1);
    app_time_service_stop();
    assert(stops==1&&ntp_closes==1);

    // Existing online connections belong to their foreground owner.
    wifi=(read_pico_transfer_status_t){.mode=READ_PICO_TRANSFER_MODE_STA,.state=READY,.network_ready=true};
    assert(app_time_service_manual_begin(30000)==ESP_OK);
    assert(app_time_service_manual_poll(30000,&received)==ESP_ERR_NOT_FINISHED);
    const time_t good_wall=wall;
    wall=42;
    assert(app_time_service_manual_poll(32500,&received)==ESP_ERR_INVALID_RESPONSE);
    assert(wall==good_wall+2&&!received&&stored==good_wall&&stops==1&&wifi.network_ready);
    assert(app_time_service_manual_begin(33000)==ESP_OK);
    assert(app_time_service_manual_poll(33000,&received)==ESP_ERR_NOT_FINISHED);
    pmu_fails=true;wall+=1;
    assert(app_time_service_manual_poll(33500,&received)==ESP_FAIL&&received==wall&&s_pmu_pending);
    pmu_fails=false;
    app_time_service_poll(40000,true);app_time_service_poll(50500,true);
    assert(!s_pmu_pending&&stops==1);

    wifi.state=READ_PICO_TRANSFER_UPLOADING;
    assert(app_time_service_manual_begin(52000)==ESP_ERR_INVALID_STATE&&stops==1);
    wifi=(read_pico_transfer_status_t){0};ota=true;
    assert(app_time_service_manual_begin(53000)==ESP_ERR_INVALID_STATE);
    ota=false;
    assert(app_time_service_manual_begin(54000)==ESP_OK);
    assert(app_time_service_manual_poll(84001,&received)==ESP_ERR_TIMEOUT&&stops==2);
    assert(app_time_service_manual_begin(85000)==ESP_OK);
    app_time_service_stop();
    assert(stops==3&&!ntp_active&&app_time_service_manual_poll(85001,&received)==ESP_ERR_INVALID_STATE);
    const unsigned before_auto=connects;
    wall=stored+21600;
    cloud=true;
    app_time_service_poll(s_next_attempt+9000,true);
    assert(connects==before_auto && !stored_attempt);
    cloud=false;
    app_time_service_poll(s_next_attempt+10000,true);
    assert(connects==before_auto+1&&s_job==CLOCK_AUTOMATIC&&stored_attempt==wall);
    app_time_service_poll(s_deadline+1000,true);
    assert(stops==4&&s_job==CLOCK_IDLE&&stored!=stored_attempt);
    app_time_service_poll(s_next_attempt-1,true);
    assert(connects==before_auto+1);

    // 模拟重启和外部时钟恢复。/ Simulate reboot and wall-clock restoration.
    s_loaded=false;s_next_attempt=0;s_next_saved_check=0;s_last_poll=-1000;s_idle_since=-1;
    wall=stored_attempt+21599;
    app_time_service_poll(0,true);app_time_service_poll(10000,true);
    assert(connects==before_auto+1);
    ++wall;
    app_time_service_poll(11000,true);
    assert(connects==before_auto+2&&s_job==CLOCK_AUTOMATIC);
    wifi.network_ready=true;wifi.state=READY;
    app_time_service_poll(12000,true);app_time_service_poll(13000,true);
    assert(stored==wall&&s_job==CLOCK_IDLE&&stops==5&&!ntp_active);

    // Both cloud providers share the HTTPS hook. OTA can use the same hook while busy.
    const unsigned opened=ntp_opens, connected=connects;
    const int64_t due=s_next_attempt;
    wifi=(read_pico_transfer_status_t){.mode=READ_PICO_TRANSFER_MODE_STA,.state=READY,.network_ready=true};
    cloud=true;
    wall=stored+21599;
    assert(app_time_service_prepare_https()==ESP_OK);
    app_time_service_poll(due-1000,false);
    assert(ntp_opens==opened&&s_job==CLOCK_IDLE);
    ++wall;
    ntp_reply=false;
    assert(app_time_service_prepare_https()==ESP_OK);
    app_time_service_poll(due,false);
    assert(ntp_opens==opened+1&&s_job==CLOCK_FOREGROUND&&stored_attempt==wall);
    app_time_service_stop_auto();
    assert(app_time_service_prepare_https()==ESP_OK);
    app_time_service_poll(due+100,false);
    assert(ntp_opens==opened+1&&s_job==CLOCK_FOREGROUND);
    ntp_reply=true;wall+=1;
    app_time_service_poll(due+500,false);
    assert(s_job==CLOCK_IDLE&&stored==wall&&pmu.unix_sec==wall&&stops==5&&connects==connected);

    cloud=false;ota=true;
    int64_t now=s_next_attempt;
    wall=stored+21600;
    ntp_reply=false;
    assert(app_time_service_prepare_https()==ESP_OK);
    app_time_service_poll(now,false);
    app_time_service_poll(now+15000,false);
    assert(s_job==CLOCK_IDLE&&!ntp_active&&stored!=stored_attempt&&wifi.network_ready);
    app_time_service_network_connected();
    app_time_service_poll(now+16000,false);
    assert(ntp_opens==opened+2&&stops==5&&connects==connected);

    // Discovering no saved profile must not delay calibration once an app connects.
    now=s_next_attempt;wall=stored_attempt+21600;
    s_next_saved_check=now+CLOCK_INTERVAL_MS;
    ota=false;
    app_time_service_network_connected();
    app_time_service_poll(now,false);
    assert(s_job==CLOCK_FOREGROUND&&ntp_opens==opened+3);
    wifi=(read_pico_transfer_status_t){0};
    app_time_service_poll(now+100,false);
    assert(s_job==CLOCK_IDLE&&!ntp_active&&stops==5);

    // A lost clock still bootstraps before HTTPS and records the success once.
    wifi=(read_pico_transfer_status_t){.mode=READ_PICO_TRANSFER_MODE_STA,.state=READY,.network_ready=true};
    wall=0;
    assert(app_time_service_prepare_https()==ESP_ERR_TIMEOUT&&!atomic_load(&s_sntp_busy));
    ntp_reply=true;
    assert(app_time_service_prepare_https()==ESP_OK&&!atomic_load(&s_sntp_busy));
    assert(stored!=wall);
    app_time_service_poll(now+110,false);
    assert(stored==wall&&s_pmu_pending&&s_job==CLOCK_IDLE&&ntp_opens==opened+3);
    assert(app_time_service_prepare_https()==ESP_OK);
    app_time_service_poll(now+120,false);
    assert(s_job==CLOCK_IDLE&&connects==connected);
    return 0;
}
'''
with tempfile.TemporaryDirectory(prefix="clock-service-", dir=root / "build") as tmp:
    test = Path(tmp) / "clock.c"
    test.write_text(harness + source + checks)
    app = test.with_suffix("")
    subprocess.run(["cc", "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined",
                    str(test), "-o", str(app)], check=True)
    subprocess.run([str(app)], check=True)
print("Clock service passed: six-hour retry across reboot, foreground Wi-Fi reuse, cold HTTPS bootstrap, manual calibration and PMU recovery.")
