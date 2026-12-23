/* SPDX-License-Identifier: Apache-2.0 */
#include "time_zone.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    const char *id, *zh, *en;
    app_time_zone_region_t region;
    int16_t initial;
    uint16_t first, count;
} city_t;
#include "time_zone_data.inc"

enum {
    CITY_COUNT = sizeof(s_cities) / sizeof(*s_cities),
    FIXED_FIRST = 256,
    FIXED_LAST = FIXED_FIRST + (APP_ZONE_FIXED_MAX - APP_ZONE_FIXED_MIN) / APP_ZONE_FIXED_STEP
};

bool app_zone_valid(app_time_zone_t zone) {
    return zone < CITY_COUNT || (zone >= FIXED_FIRST && zone <= FIXED_LAST);
}

bool app_zone_fixed_offset(app_time_zone_t zone, int *minutes) {
    if (zone < FIXED_FIRST || zone > FIXED_LAST) return false;
    if (minutes) *minutes = APP_ZONE_FIXED_MIN + (zone - FIXED_FIRST) * APP_ZONE_FIXED_STEP;
    return true;
}

bool app_zone_make_fixed(int minutes, app_time_zone_t *zone) {
    if (minutes < APP_ZONE_FIXED_MIN || minutes > APP_ZONE_FIXED_MAX ||
        minutes % APP_ZONE_FIXED_STEP != 0) return false;
    *zone = FIXED_FIRST + (minutes - APP_ZONE_FIXED_MIN) / APP_ZONE_FIXED_STEP;
    return true;
}

const char *app_zone_city_name(app_time_zone_t zone, bool english) {
    if (zone >= CITY_COUNT) return NULL;
    return english ? s_cities[zone].en : s_cities[zone].zh;
}

unsigned app_zone_city_count(app_time_zone_region_t region) {
    unsigned count = 0;
    for (unsigned i = 0; i < CITY_COUNT; ++i)
        if (s_cities[i].region == region) ++count;
    return count;
}

app_time_zone_t app_zone_city_at(app_time_zone_region_t region, unsigned index) {
    for (unsigned i = 0; i < CITY_COUNT; ++i)
        if (s_cities[i].region == region && index-- == 0) return i;
    return UINT16_MAX;
}

void app_zone_format_offset(int minutes, char *out, size_t size) {
    snprintf(out, size, "UTC%c%02d:%02d", minutes < 0 ? '-' : '+', abs(minutes) / 60,
             abs(minutes) % 60);
}

bool app_zone_parse(const char *id, app_time_zone_t *zone) {
    if (!id) return false;
    for (unsigned i = 0; i < CITY_COUNT; ++i) {
        if (strcmp(id, s_cities[i].id) != 0) continue;
        *zone = i;
        return true;
    }
    if (strlen(id) != 9 || memcmp(id, "UTC", 3) != 0 || (id[3] != '+' && id[3] != '-') ||
        id[6] != ':' || id[4] < '0' || id[4] > '9' || id[5] < '0' || id[5] > '9' ||
        id[7] < '0' || id[7] > '5' || id[8] < '0' || id[8] > '9') return false;
    int minutes = ((id[4] - '0') * 10 + id[5] - '0') * 60 + (id[7] - '0') * 10 + id[8] - '0';
    if (minutes == 0 && id[3] == '-') return false;
    return app_zone_make_fixed(id[3] == '-' ? -minutes : minutes, zone);
}

void app_zone_id(app_time_zone_t zone, char id[APP_ZONE_ID_SIZE]) {
    int minutes;
    if (app_zone_fixed_offset(zone, &minutes)) {
        app_zone_format_offset(minutes, id, APP_ZONE_ID_SIZE);
        return;
    }
    if (zone >= CITY_COUNT) zone = APP_ZONE_BEIJING;
    snprintf(id, APP_ZONE_ID_SIZE, "%s", s_cities[zone].id);
}

int app_zone_offset(app_time_zone_t zone, time_t utc) {
    int fixed;
    if (app_zone_fixed_offset(zone, &fixed)) return fixed;
    if (zone >= CITY_COUNT) zone = APP_ZONE_BEIJING;
    const city_t *city = &s_cities[zone];
    const int64_t minute = (int64_t)utc / 60;
    unsigned low = city->first, high = low + city->count;
    while (low < high) {
        unsigned middle = low + (high - low) / 2;
        if (s_transition_minutes[middle] <= minute) low = middle + 1;
        else high = middle;
    }
    return low == city->first ? city->initial : s_transition_offsets[low - 1];
}

bool app_zone_localtime(app_time_zone_t zone, time_t utc, struct tm *local) {
    time_t shifted = utc + app_zone_offset(zone, utc) * 60;
    return gmtime_r(&shifted, local) != NULL;
}

uint32_t app_zone_day(app_time_zone_t zone, time_t utc) {
    const int64_t shifted = (int64_t)utc + app_zone_offset(zone, utc) * 60;
    return shifted > 0 ? (uint32_t)(shifted / 86400) : 0;
}

bool app_zone_to_utc(app_time_zone_t zone, int64_t wall, int preferred_offset, time_t *utc) {
    const int offsets[] = {
        app_zone_offset(zone, (time_t)(wall - 86400)),
        app_zone_offset(zone, (time_t)(wall + 86400)),
    };
    bool found = false;
    for (size_t i = 0; i < sizeof(offsets) / sizeof(*offsets); ++i) {
        time_t candidate = (time_t)(wall - offsets[i] * 60);
        if (app_zone_offset(zone, candidate) != offsets[i]) continue;
        if (offsets[i] == preferred_offset) {
            *utc = candidate;
            return true;
        }
        if (!found || candidate < *utc) *utc = candidate;
        found = true;
    }
    return found;
}
