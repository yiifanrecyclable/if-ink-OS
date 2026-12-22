/* SPDX-License-Identifier: Apache-2.0
 * 校时可短暂使用已保存的 WiFi，自动尝试最多每六小时一次。
 * Calibration can borrow saved WiFi; automatic attempts run at most once every six hours.
 */
#include "time_service.h"
#include <stdatomic.h>
#include <sys/time.h>
#include <time.h>
#include "esp_log.h"
#include "esp_netif_sntp.h"
#include "read_pico_transfer.h"
#include "read_pico_pmu.h"
#include "cloud/cloud_sync.h"
#include "ota_online.h"
#include "sleep.h"
#include "nvs.h"
#include "operation_log.h"

typedef enum { CLOCK_IDLE, CLOCK_AUTOMATIC, CLOCK_FOREGROUND, CLOCK_MANUAL } clock_job_t;
static bool s_owned,s_loaded,s_pmu_pending,s_temporary_wifi;
static clock_job_t s_job;
static uint32_t s_last_sync,s_last_attempt;
static int64_t s_next_attempt,s_deadline,s_pmu_retry,s_last_poll=-1000,s_idle_since=-1;
static int64_t s_next_saved_check;
static atomic_bool s_network_request,s_sntp_busy;
static _Atomic uint32_t s_bootstrap_sync;
static struct timeval s_before_ntp;
static int64_t s_before_ntp_ms;

#define CLOCK_INTERVAL_MS INT64_C(21600000)
#define CLOCK_MIN_UTC INT64_C(1704067200)
#define CLOCK_MAX_UTC INT64_C(4102444799)

static bool clock_valid(time_t epoch) {
    return epoch >= CLOCK_MIN_UTC && epoch <= CLOCK_MAX_UTC;
}

static bool claim_sntp(void) {
    bool idle = false;
    return atomic_compare_exchange_strong(&s_sntp_busy,&idle,true);
}

void app_time_service_network_connected(void) {
    atomic_store(&s_network_request,true);
}

esp_err_t app_time_service_prepare_https(void) {
    if (time(NULL) >= CLOCK_MIN_UTC) {
        app_time_service_network_connected();
        return ESP_OK;
    }
    // 与界面任务互斥，避免同时初始化全局 SNTP 实例。
    // Share exclusive ownership of the global SNTP instance with the UI task.
    if (!claim_sntp()) return ESP_ERR_INVALID_STATE;
    if (time(NULL) >= CLOCK_MIN_UTC) {
        atomic_store(&s_sntp_busy,false);
        app_time_service_network_connected();
        return ESP_OK;
    }
    uint32_t utc;
    esp_err_t err = read_pico_transfer_sync_time_online(&utc);
    if (err == ESP_OK && clock_valid(utc)) atomic_store(&s_bootstrap_sync,utc);
    atomic_store(&s_sntp_busy,false);
    return err;
}

static void stop_sntp(void) {
    if (s_owned) {
        esp_netif_sntp_deinit();
        s_owned = false;
        atomic_store(&s_sntp_busy,false);
    }
}

static void stop_current(void) {
    stop_sntp();
    if (s_temporary_wifi) (void)read_pico_transfer_try_stop_if_idle();
    s_temporary_wifi = false;
    s_job = CLOCK_IDLE;
}

void app_time_service_stop(void) {
    atomic_store(&s_network_request,false);
    stop_current();
}

void app_time_service_stop_auto(void) {
    if (s_job == CLOCK_AUTOMATIC) stop_current();
}

static void load_last_sync(void) {
    if (s_loaded) return;
    nvs_handle_t h;
    if (nvs_open("if_clock",NVS_READONLY,&h) == ESP_OK) {
        (void)nvs_get_u32(h,"last_ntp",&s_last_sync);
        (void)nvs_get_u32(h,"last_try",&s_last_attempt);
        nvs_close(h);
    }
    if (!clock_valid(s_last_sync)) s_last_sync = 0;
    if (!clock_valid(s_last_attempt)) s_last_attempt = 0;
    s_loaded = true;
}

uint32_t app_time_service_last_sync(void) { return s_last_sync; }

static void persist_epoch(const char *key, uint32_t epoch) {
    nvs_handle_t h;
    if (nvs_open("if_clock",NVS_READWRITE,&h) == ESP_OK) {
        if (nvs_set_u32(h,key,epoch) == ESP_OK) (void)nvs_commit(h);
        nvs_close(h);
    }
}

static esp_err_t start_sntp(int64_t now) {
    if (!claim_sntp()) return ESP_ERR_INVALID_STATE;
    gettimeofday(&s_before_ntp,NULL);
    s_before_ntp_ms = now;
    esp_sntp_config_t cfg = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
    esp_err_t err = esp_netif_sntp_init(&cfg);
    if (err == ESP_OK) { s_owned = true; s_deadline = now + 15000; }
    else atomic_store(&s_sntp_busy,false);
    operation_log_event(OPLOG_CLOCK,0,err,0,0,0);
    return err;
}

static void record_sync(int64_t now, uint32_t utc) {
    s_loaded = true;
    s_last_sync = utc;
    s_next_attempt = now + CLOCK_INTERVAL_MS;
    persist_epoch("last_ntp",utc);
}

static esp_err_t finish_sntp(int64_t now, uint32_t *received) {
    const time_t wall = time(NULL);
    if (!clock_valid(wall)) {
        // SNTP 已写过系统时钟；无效响应恢复原时刻并计入等待时间。
        // SNTP already set the wall clock; restore an invalid reply plus elapsed time.
        struct timeval before = s_before_ntp;
        const int64_t elapsed_us = (now - s_before_ntp_ms) * 1000 + before.tv_usec;
        before.tv_sec += elapsed_us / 1000000;
        before.tv_usec = elapsed_us % 1000000;
        (void)settimeofday(&before,NULL);
        return ESP_ERR_INVALID_RESPONSE;
    }
    record_sync(now,(uint32_t)wall);
    if (received) *received = s_last_sync;
    esp_err_t err = app_sync_time_to_pmu();
    if (s_job == CLOCK_MANUAL && err == ESP_OK) {
        err = read_pico_pmu_cmd(PMU_CMD_TIME_GET,NULL,0);
        if (err == ESP_OK) {
            const pmu_snapshot_t *pmu = read_pico_pmu_get();
            if (!pmu || !pmu->time_synced || pmu->unix_sec < s_last_sync ||
                pmu->unix_sec - s_last_sync > 10) err = ESP_ERR_INVALID_RESPONSE;
        }
    }
    s_pmu_pending = err != ESP_OK;
    s_pmu_retry = now + 5000;
    operation_log_event(OPLOG_CLOCK,1,err,s_job == CLOCK_MANUAL,0,0);
    return err;
}

static bool foreground_network_busy(void) {
    cloud_status_t cloud = {0};
    if_update_status_t update = {0};
    cloud_get_status(&cloud);
    if_update_get_status(&update);
    return cloud.busy || update.busy;
}

static bool sta_ready(read_pico_transfer_status_t status) {
    return status.mode == READ_PICO_TRANSFER_MODE_STA && status.network_ready;
}

static esp_err_t begin_sync(int64_t now, clock_job_t job) {
    if (s_job != CLOCK_IDLE || foreground_network_busy()) return ESP_ERR_INVALID_STATE;
    read_pico_transfer_status_t network = {0};
    read_pico_transfer_get_status(&network);
    if (network.state == READ_PICO_TRANSFER_UPLOADING) return ESP_ERR_INVALID_STATE;
    if (sta_ready(network)) {
        s_job = job;
        s_deadline = now + 15000;
        return ESP_OK;
    }
    if (network.state != READ_PICO_TRANSFER_STOPPED &&
        (network.state != READ_PICO_TRANSFER_ERROR || !read_pico_transfer_try_stop_if_idle()))
        return ESP_ERR_INVALID_STATE;
    // 依序试已保存网络，避免在界面任务里等待扫描。
    // Try saved profiles in order without a blocking scan on the UI task.
    const read_pico_transfer_cfg_t cfg = {
        .mode=READ_PICO_TRANSFER_MODE_STA, .network_only=true, .try_saved_without_scan=true,
    };
    esp_err_t err = read_pico_transfer_start(&cfg);
    if (err == ESP_OK) {
        s_job = job;
        s_temporary_wifi = true;
        s_deadline = now + 30000;
    }
    return err;
}

esp_err_t app_time_service_manual_begin(int64_t now) {
    app_time_service_stop_auto();
    if (s_job == CLOCK_FOREGROUND) stop_current();
    return begin_sync(now,CLOCK_MANUAL);
}

static esp_err_t poll_sync(int64_t now, uint32_t *received) {
    if (received) *received = 0;
    read_pico_transfer_status_t network = {0};
    read_pico_transfer_get_status(&network);
    esp_err_t err = ESP_ERR_NOT_FINISHED;
    if (network.state == READ_PICO_TRANSFER_UPLOADING ||
        (s_job != CLOCK_FOREGROUND && foreground_network_busy())) err = ESP_ERR_INVALID_STATE;
    else if (network.state == READ_PICO_TRANSFER_ERROR)
        err = network.last_error != ESP_OK ? network.last_error : ESP_FAIL;
    else if (network.mode != READ_PICO_TRANSFER_MODE_STA || network.state == READ_PICO_TRANSFER_STOPPED)
        err = ESP_ERR_INVALID_STATE;
    else if (network.network_ready && !s_owned && now < s_deadline) {
        err = start_sntp(now);
        if (err == ESP_OK) return ESP_ERR_NOT_FINISHED;
    } else if (s_owned && network.network_ready && esp_netif_sntp_sync_wait(0) == ESP_OK)
        err = finish_sntp(now, received);
    else if (now >= s_deadline) err = ESP_ERR_TIMEOUT;
    if (err != ESP_ERR_NOT_FINISHED) stop_current();
    return err;
}

esp_err_t app_time_service_manual_poll(int64_t now, uint32_t *received) {
    return s_job == CLOCK_MANUAL ? poll_sync(now,received) : ESP_ERR_INVALID_STATE;
}

static bool sync_due(int64_t now, time_t wall) {
    return now >= s_next_attempt &&
        !(s_last_sync && wall >= s_last_sync && wall-s_last_sync < CLOCK_INTERVAL_MS/1000) &&
        !(s_last_attempt && wall >= s_last_attempt && wall-s_last_attempt < CLOCK_INTERVAL_MS/1000);
}

static void record_attempt(int64_t now, time_t wall) {
    s_next_attempt = now + CLOCK_INTERVAL_MS;
    if (!clock_valid(wall)) return;
    s_last_attempt = (uint32_t)wall;
    // 跨重启继续退避，最近成功时间仍只记录成功结果。
    // Preserve the retry window across reboot while keeping last-success separate.
    persist_epoch("last_try",s_last_attempt);
}

static void start_foreground_sync(int64_t now) {
    const time_t wall = time(NULL);
    if (!clock_valid(wall) || !sync_due(now,wall)) return;
    read_pico_transfer_status_t network;
    read_pico_transfer_get_status(&network);
    if (!sta_ready(network) || network.state == READ_PICO_TRANSFER_UPLOADING) return;
    if (start_sntp(now) != ESP_OK) return;
    s_job = CLOCK_FOREGROUND;
    record_attempt(now,wall);
}

void app_time_service_poll(int64_t now,bool idle){
    load_last_sync();
    const uint32_t bootstrap = atomic_exchange(&s_bootstrap_sync,0);
    if (bootstrap) {
        record_sync(now,bootstrap);
        s_pmu_pending = true;
        s_pmu_retry = now;
    }
    if (atomic_exchange(&s_network_request,false) && s_job == CLOCK_IDLE) start_foreground_sync(now);
    if (s_job == CLOCK_FOREGROUND) {(void)poll_sync(now,NULL);return;}
    if(s_job==CLOCK_MANUAL)return;
    if(!idle){s_idle_since=-1;app_time_service_stop_auto();return;}
    if(s_idle_since<0)s_idle_since=now;
    if(now-s_idle_since<10000)return;
    if(now-s_last_poll<1000)return;
    s_last_poll=now;
    if(s_job==CLOCK_AUTOMATIC){(void)poll_sync(now,NULL);return;}
    if(foreground_network_busy())return;
    read_pico_transfer_status_t network={0};read_pico_transfer_get_status(&network);
    if(network.state==READ_PICO_TRANSFER_UPLOADING)return;
    if(s_pmu_pending&&now>=s_pmu_retry){
        esp_err_t e=app_sync_time_to_pmu();operation_log_event(OPLOG_CLOCK,2,e,0,0,0);
        s_pmu_pending=e!=ESP_OK;
        s_pmu_retry=now+30000;
    }
    const time_t wall = time(NULL);
    if (!sync_due(now,wall)) return;
    if (!sta_ready(network)) {
        if (now < s_next_saved_check) return;
        if (network.state!=READ_PICO_TRANSFER_STOPPED && network.state!=READ_PICO_TRANSFER_ERROR) return;
        char ssid[33];
        bool saved = false;
        esp_err_t err = read_pico_transfer_get_saved_wifi(ssid,&saved);
        if (err == ESP_ERR_INVALID_STATE) return;
        if (err != ESP_OK || !saved) {s_next_saved_check=now+CLOCK_INTERVAL_MS;return;}
    }
    record_attempt(now,wall);
    esp_err_t err = begin_sync(now,CLOCK_AUTOMATIC);
    operation_log_event(OPLOG_CLOCK,3,err,s_temporary_wifi,0,0);
}
