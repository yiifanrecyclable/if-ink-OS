/* SPDX-License-Identifier: Apache-2.0
 * 模拟器不联网校时。/ Simulator previews never synchronize network time.
 */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
static inline void app_time_service_stop(void){}
static inline void app_time_service_stop_auto(void){}
static inline void app_time_service_network_connected(void){}
static inline void app_time_service_poll(int64_t ms,bool idle){(void)ms;(void)idle;}
static inline esp_err_t app_time_service_manual_begin(int64_t ms){(void)ms;return ESP_ERR_NOT_SUPPORTED;}
static inline esp_err_t app_time_service_manual_poll(int64_t ms,uint32_t *received){(void)ms;*received=0;return ESP_ERR_NOT_SUPPORTED;}
static inline uint32_t app_time_service_last_sync(void){return 0;}
