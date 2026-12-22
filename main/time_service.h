/* SPDX-License-Identifier: Apache-2.0
 * UI 任务驱动的有界后台校时。/ Bounded time calibration driven by the UI task.
 */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
/// 空闲时每六小时尝试一次，可短暂使用已保存的网络。
/// Attempt every six hours when idle; temporarily borrow saved WiFi when needed.
void app_time_service_poll(int64_t now_ms,bool idle);
/// 复用已连接的 STA 校时。可从联网任务调用，不等待 SNTP。
/// Request calibration over connected STA. Safe for network tasks; does not wait for SNTP.
void app_time_service_network_connected(void);
/// HTTPS 所需的初始时间缺失时先校时；已有时间时仅通知界面任务按需后台校时。
/// Bootstrap a missing HTTPS clock; otherwise request background calibration.
esp_err_t app_time_service_prepare_https(void);
/// 发起手动校时并由设置页轮询；ESP_ERR_NOT_FINISHED 表示仍在等待。
/// Begin explicit calibration and poll from Settings; ESP_ERR_NOT_FINISHED means pending.
esp_err_t app_time_service_manual_begin(int64_t now_ms);
esp_err_t app_time_service_manual_poll(int64_t now_ms, uint32_t *received);
uint32_t app_time_service_last_sync(void);
/// 前台联网或睡眠优先；只释放本服务拥有的资源。/ Foreground networking and sleep take priority; release only owned resources.
void app_time_service_stop(void);
void app_time_service_stop_auto(void);
