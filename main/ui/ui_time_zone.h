/* SPDX-License-Identifier: Apache-2.0 */
#pragma once

#include "ui_kit.h"
#include "time_zone.h"

const char *ui_time_zone_region_name(app_time_zone_region_t region);
void ui_time_zone_label(app_time_zone_t zone, time_t utc, char *label, size_t size);
void ui_time_zone_draw_link(uint8_t *fb, EpdRect rect, const char *label);
void ui_time_zone_draw_city(uint8_t *fb, EpdRect rect, app_time_zone_t zone,
                            app_time_zone_t selected, time_t now);
