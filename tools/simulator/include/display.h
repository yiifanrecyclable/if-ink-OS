/* SPDX-License-Identifier: Apache-2.0 */
#pragma once
#include "epd_highlevel.h"
static inline void display_set_bulk_io(bool b){(void)b;}
static inline int update_display_area_with(void *a,const void *b,int c,EpdRect d){(void)a;(void)b;(void)c;(void)d;return 0;}
static inline int update_display_white(void *a){(void)a;return 0;}
static inline int update_display_with(void *a,const void *b,int c){(void)a;(void)b;(void)c;return 0;}
static inline int update_display_full(void *a){(void)a;return 0;}
static inline int update_display_fast_page(void *a){(void)a;return 0;}
static inline int update_display_image_gray(void *a){(void)a;return 0;}
static inline int update_display_home_clean(void *a,bool home_setting){(void)a;(void)home_setting;return 0;}
static inline int update_display_water_turn(void *a,EpdRect r,int dir,bool landscape){(void)a;(void)r;(void)dir;(void)landscape;return 0;}
static inline int update_display_area_diff_with(void *a,const void *b,int c,EpdRect d){(void)a;(void)b;(void)c;(void)d;return 0;}
static inline bool display_area_changed(const void *hl,EpdRect physical){(void)hl;(void)physical;return false;}
static inline int update_display_reader_area(void *hl,const void *wave,int mode,EpdRect area,bool full){(void)hl;(void)wave;(void)mode;(void)area;(void)full;return 0;}
static inline int update_display_reader_status(void *hl,EpdRect area){(void)hl;(void)area;return 0;}
static inline int update_display_area_full_with(void *a,const void *b,int c,EpdRect d){(void)a;(void)b;(void)c;(void)d;return 0;}
static inline int update_display_mode_diff(void *a,int mode){(void)a;(void)mode;return 0;}
static inline void guard_draw_result(void *a,int b){(void)a;(void)b;}

static inline int update_display_natural_page(void *hl,EpdRect art){(void)hl;(void)art;return 0;}

static inline int update_display_natural_area(void *hl,EpdRect area){(void)hl;(void)area;return 0;}

static inline int update_display_navigation_page(void *hl,EpdRect art,EpdRect nav){(void)hl;(void)art;(void)nav;return 0;}
static inline int update_display_root_page(void *hl,EpdRect art,EpdRect nav){return update_display_navigation_page(hl,art,nav);}
static inline int update_display_cover_frame(void *hl,EpdRect art,EpdRect nav,EpdRect midtone,bool root){(void)hl;(void)art;(void)nav;(void)midtone;(void)root;return 0;}
static inline int update_display_shelf_entry(void *hl,EpdRect art,EpdRect nav,const EpdRect *covers,unsigned count,EpdRect midtone){(void)hl;(void)art;(void)nav;(void)covers;(void)count;(void)midtone;return 0;}
#define DISPLAY_CONTENT_REGION_MAX 4
static inline void display_content_cleanup_next(const EpdRect *regions,unsigned count){(void)regions;(void)count;}
static inline int update_display_content_turn(void *hl,EpdRect area,const EpdRect *regions,unsigned count,EpdRect midtone){(void)hl;(void)area;(void)regions;(void)count;(void)midtone;return 0;}
