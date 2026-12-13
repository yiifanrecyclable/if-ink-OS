/* SPDX-License-Identifier: Apache-2.0 */
#pragma once

#ifdef IFINK_NAV_REFRESH_TRACE
enum { DISPLAY_TRACE_HIGHLEVEL, DISPLAY_TRACE_COMPOSITE };
void display_trace_timing(int engine, int diff_us, int scan_us, int copy_us);
void display_trace_diff(int changed_width, int changed_height, int phases, int result);
void display_trace_heatmap_white(unsigned pixels, int phase, int phases, int result);
#endif
