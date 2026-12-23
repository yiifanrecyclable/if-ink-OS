/* SPDX-License-Identifier: Apache-2.0
 * 中文：按设备偏好转换本地日期，独立于 C 库和 TF 文件系统时钟。
 * English: Convert dates using the device preference, apart from libc and the TF filesystem clock.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>

typedef uint16_t app_time_zone_t;
typedef enum {
    APP_ZONE_ASIA, APP_ZONE_EUROPE, APP_ZONE_AFRICA, APP_ZONE_NORTH_AMERICA,
    APP_ZONE_SOUTH_AMERICA, APP_ZONE_OCEANIA, APP_ZONE_REGION_COUNT
} app_time_zone_region_t;

enum { APP_ZONE_BEIJING = 0, APP_ZONE_FIXED_MIN = -12 * 60, APP_ZONE_FIXED_MAX = 14 * 60,
       APP_ZONE_FIXED_STEP = 15, APP_ZONE_ID_SIZE = 40 };

bool app_zone_valid(app_time_zone_t zone);
const char *app_zone_city_name(app_time_zone_t zone, bool english);
unsigned app_zone_city_count(app_time_zone_region_t region);
app_time_zone_t app_zone_city_at(app_time_zone_region_t region, unsigned index);
bool app_zone_fixed_offset(app_time_zone_t zone, int *minutes);
bool app_zone_make_fixed(int minutes, app_time_zone_t *zone);

/// 使用稳定的城市名或 UTC 偏移保存设置。/ Persist the stable city ID or UTC offset.
bool app_zone_parse(const char *id, app_time_zone_t *zone);
void app_zone_id(app_time_zone_t zone, char id[APP_ZONE_ID_SIZE]);
void app_zone_format_offset(int minutes, char *out, size_t size);
int app_zone_offset(app_time_zone_t zone, time_t utc);
bool app_zone_localtime(app_time_zone_t zone, time_t utc, struct tm *local);
uint32_t app_zone_day(app_time_zone_t zone, time_t utc);

/// wall 为按 UTC 编码的本地表盘读数。跳时缺口返回 false，重叠时间优先保留编辑前的偏移。
/// wall encodes the local clock fields as UTC. Reject gaps and prefer the original offset in overlaps.
bool app_zone_to_utc(app_time_zone_t zone, int64_t wall, int preferred_offset, time_t *utc);
