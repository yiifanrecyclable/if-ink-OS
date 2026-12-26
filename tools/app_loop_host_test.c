/* SPDX-License-Identifier: Apache-2.0
 * 中文：运行真实主循环，用确定性触摸和任务延时退出验证调度。
 * English: Run the real loop with deterministic touch and task-delay exit.
 */
#include "app_loop.h"
#include "bundled_assets.h"
#include "esp_app_desc.h"
#include "settings.h"
#include "app_registry.h"
#include "esp_timer.h"
esp_err_t bundled_assets_install(void){return ESP_OK;}
#include "ui_gesture.h"
#include "ui_menu.h"
#include "ui_power_dialog.h"
#include <assert.h>
#include <setjmp.h>
#include <stdio.h>
#include <string.h>

const app_desc_t app_book = {.title="book"};
const app_desc_t app_transfer = {.title="transfer"};
static int pending_error;
static bool reader_active;
static unsigned home_prewarms;
static unsigned prepare_splash_draws, startup_home_prepares, startup_shelf_prepares;
static bool setup_completed;
static bool expect_reader_prepare;
static unsigned restored_reading_font;
static int enters, fulls;
static app_redraw_t finish_setup(app_ctx_t *ctx) {
    ctx->request_app = app_home_page();
    return APP_REDRAW_NONE;
}
const app_desc_t app_first_setup = {.title="setup", .on_tick=finish_setup};
const esp_app_desc_t *esp_app_get_description(void) {
    static const esp_app_desc_t desc = {.version="0.2.10-beta.3"};
    return &desc;
}
first_setup_state_t app_settings_first_setup(void) {
    return setup_completed ? FIRST_SETUP_DONE : FIRST_SETUP_NETWORK;
}
void ui_prepare_splash_draw(uint8_t *fb, const char *version) {
    (void)fb;
    assert(!strcmp(version,"0.2.10-beta.3"));
    ++prepare_splash_draws;
}
void app_dashboard_prepare_startup(int64_t deadline_us) {
    assert(deadline_us == esp_timer_get_time()+2500000);
    if (expect_reader_prepare) assert(enters==1 && !fulls);
    ++startup_home_prepares;
}
void app_book_prepare_startup_content(int64_t deadline_us) {
    assert(deadline_us == esp_timer_get_time()+5000000);
    assert(startup_home_prepares==1);
    ++startup_shelf_prepares;
}
static unsigned power_dialog_draws, power_dialog_taps, poweroffs;
esp_err_t app_book_flush_pending(void){return pending_error;}
bool app_book_reader_active(void){return reader_active;}
const char *app_book_sleep_resume_path(void){return NULL;}
bool app_font_activate_system(void){return true;}
void app_font_restore_reading(const char *path) {
    assert(!strcmp(path,"other") && startup_home_prepares==1 && startup_shelf_prepares==1);
    ++restored_reading_font;
}
EpdRect ui_power_dialog_rect(void) {return (EpdRect){72,240,540,700};}
void ui_power_dialog_draw(uint8_t* fb) {(void)fb;++power_dialog_draws;}
ui_power_action_t ui_power_dialog_handle(const ui_gesture_event_t* event) {
    if (event->type != UI_GESTURE_TAP) return UI_POWER_ACTION_NONE;
    ++power_dialog_taps;
    return UI_POWER_ACTION_SHUTDOWN;
}
void ui_power_final_draw(uint8_t* fb,bool restarting) {(void)fb;(void)restarting;}

static unsigned cache_invalidations;
void book_index_cache_invalidate_all(void){++cache_invalidations;}
static jmp_buf done;
typedef struct { int x, y, count, error; } sample_t;
static sample_t samples[32];
static int sample_count, step, ticks, exits, touch_calls, keys[3], events[16];
static int menus, highlights, restores, mode, tick_consumed[32];
static int long_keys;
static app_redraw_t long_key(app_ctx_t* c, int k) { assert(k==UI_KEY_2); ++long_keys; c->request_menu=true; return APP_REDRAW_NONE; }
static app_redraw_t response;
static bool request_on_touch, request_on_tick, menu_on_tick, menu_on_touch, cancel_clobber;
static int navigation_presents;
static bool home_on_touch, home_on_tick, home_on_key, start_second;
static int home_enters, home_renders, last_menu_leaf, rendered_leaf;
static const app_desc_t* menu_background;
static app_desc_t first, second;
static bool full_tick, lock_due, font_due, power_menu;
static bool resume_pending;
static bool ota_pending;
static unsigned accepted_slot, rejected_slot, failed_boot_draws, confirm_attempts, confirm_failures, boot_notices;
static esp_err_t reject_error;
bool pico_ota_needs_boot_check(void){return ota_pending;}
esp_err_t pico_ota_confirm_running(void){
    assert(!resume_pending);
    if (++confirm_attempts <= confirm_failures) return ESP_ERR_INVALID_STATE;
    ++accepted_slot;return ESP_OK;
}
esp_err_t pico_ota_reject_running(void){++rejected_slot;return reject_error;}
bool display_resume_clean_pending(void){return resume_pending;}
void display_resume_clean_next(void){resume_pending=true;}
void display_poweroff(void){++poweroffs;}
void display_navigation_clean_next(void){}
static uint8_t idle_minutes;
static int idle_locks,before_locks;
static bool lock_confirmed;
static void before_lock(app_ctx_t *c);
static esp_err_t failing_prepare(app_ctx_t *c){before_lock(c);return ESP_ERR_INVALID_STATE;}
static bool background_busy;
uint8_t app_settings_idle_sleep_minutes(void){return idle_minutes;}
static bool prevent_idle(app_ctx_t *c){(void)c;return background_busy;}
static bool busy_until_two(app_ctx_t *c){(void)c;return step<2;}
static void before_lock(app_ctx_t *c){(void)c;++before_locks;}

static int64_t time_offset, time_step;
static int du_areas, gl_areas;
static bool media_test, sd_font, saved_sd_font;
static bool mounted_steps[32], present_steps[32];
static int media_lost, media_ready, builtin_opens, font_opens, probes, loss_step;
static int remounts;
int E0470_WAVEFORM;
int cst836u_read(void* h, cst836u_touch_t* t) {
    (void)h;
    sample_t s = samples[step];
    *t = (cst836u_touch_t){ .touched=s.count>0, .count=s.count, .x=s.x, .y=s.y };
    t->points[0].active=s.count>0;
    return s.error;
}
int cst836u_get_info(void* h,cst836u_info_t* i) {(void)h;(void)i;return 0;}
const char* esp_err_to_name(int e) {(void)e;return "test";}
int64_t esp_timer_get_time(void) {return time_offset+(int64_t)(step+1)*time_step;}
void vTaskDelay(int ms) {(void)ms;if (++step>=sample_count) longjmp(done,1);}
void guard_draw_result(EpdiyHighlevelState* h,enum EpdDrawError e) {(void)h;assert(e==0);}
enum EpdDrawError update_display_area_with(EpdiyHighlevelState*h,const void*w,int m,EpdRect a) {(void)h;(void)w;(void)a;if(m==MODE_DU)du_areas++;else if(m==MODE_GL16)gl_areas++;return 0;}
enum EpdDrawError update_display_full(EpdiyHighlevelState*h) {(void)h;fulls++;if(failed_boot_draws)--failed_boot_draws;else resume_pending=false;return 0;}
enum EpdDrawError update_display_mode(EpdiyHighlevelState*h,int m) {(void)h;(void)m;mode++;return 0;}
enum EpdDrawError update_display_mode_diff(EpdiyHighlevelState*h,int m) {(void)h;(void)m;mode++;return 0;}
enum EpdDrawError update_display_fast_page(EpdiyHighlevelState*h) {(void)h;mode++;return 0;}
enum EpdDrawError update_display_white(EpdiyHighlevelState*h) {(void)h;return 0;}
bool display_take_white_exit(void) {return false;}
void rails_idle_check(int64_t n) {(void)n;}
void read_pico_pmu_suppress_key_until_release(void) {}
static bool pmu_available;
static pmu_snapshot_t pmu_sample;
bool read_pico_pmu_ready(void) {return pmu_available;}
read_pico_pmu_key_action_t read_pico_pmu_take_key_action(void) {
    if (power_menu && step==1) return READ_PICO_PMU_KEY_LONG;
    return lock_due?READ_PICO_PMU_KEY_SHORT:READ_PICO_PMU_KEY_NONE;
}
void enter_lock_and_sleep(EpdiyHighlevelState*h,int64_t*t,void*a,bool reader) {(void)h;(void)t;(void)a;(void)reader;if(idle_minutes)assert(before_locks==idle_locks+1);lock_due=false;++idle_locks;time_offset+=1000000;}
void app_lock_wait_key_idle(int ms) {(void)ms;}
esp_err_t app_enter_host_sleep(app_sleep_mode_t mode) {(void)mode;longjmp(done,1);}
esp_err_t app_restart_host(void) {longjmp(done,1);}
void epd_poweroff(void) {}
const char* app_settings_font_path(void) {return "builtin";}
bool app_settings_reader_power_turn(void) {return false;}
bool app_settings_staged_shutdown(void) {return false;}
bool ttf_font_path_is_builtin(const char*p) {(void)p;return !font_due&&!saved_sd_font;}
bool ttf_font_ready(void) {return true;}
bool ttf_font_is_builtin(void) {return !sd_font;}
const char* ttf_font_path(void) {return "other";}
int ttf_font_open(const char*p) {(void)p;font_opens++;sd_font=true;return 0;}
void ttf_font_unload(void) {assert(media_lost>0);}
void ttf_name_preview_stop(void) {}
int ttf_font_open_builtin(void) {assert(media_lost>0);builtin_opens++;sd_font=font_due=false;return 0;}
int read_pico_sd_get_info(read_pico_sd_info_t*i) {i->present=media_test?present_steps[step]:font_due;i->mounted=media_test?mounted_steps[step]:font_due;return media_test&&!i->mounted?ESP_ERR_INVALID_STATE:0;}
void read_pico_sd_start_probe(void) {probes++;}
int read_pico_sd_remount(void) {assert(media_lost>0&&!sd_font);++remounts;return ESP_ERR_NOT_FINISHED;}
static void lost(app_ctx_t*c) {(void)c;media_lost++;loss_step=step;}
static void ready(app_ctx_t*c) {(void)c;media_ready++;}
EpdRect ui_content_refresh_area(void) {return (EpdRect){0,0,684,1000};}
const app_desc_t* app_home_page(void) {return &first;}
void app_dashboard_prepare_wake(int64_t deadline_us) {
    assert(deadline_us == 2510000 && !fulls);
    ++home_prewarms;
}
const app_desc_t* app_at(int i) {return i==0?&first:i==1?&second:NULL;}
int ui_key_hit_test(uint16_t x,uint16_t y) {return y>=1300 && x<480?x/160:-1;}
bool ui_menu_handle_hit_test(uint16_t x,uint16_t y) {return x>600 && y>1100 && y<1300;}
int ui_menu_leaf_for_app(const app_desc_t*a) {return a==&second?1:0;}
int ui_menu_leaf_count(void) {return 2;}
void ui_draw_menu_page(uint8_t*f,const app_desc_t*a,int l) {(void)f;menu_background=a;last_menu_leaf=l;menus++;}
int ui_menu_hit_test(uint16_t x,uint16_t y,int l) {(void)l;if(x==550&&y==500)return UI_MENU_HIT_NEXT;return x<500&&y>=100&&y<300?(y-100)/100:-1;}
bool ui_menu_row_rect(int l,int r,EpdRect*out) {(void)l;*out=(EpdRect){0,r*100+100,500,100};return r>=0&&r<2;}
void ui_draw_menu_row_pressed(uint8_t*f,const app_desc_t*a,int l,int r,bool p) {(void)f;(void)a;(void)l;(void)r;if(p)highlights++;else restores++;}
static void enter(app_ctx_t*c) {(void)c;enters++;}
static void leave(app_ctx_t*c) {(void)c;exits++;}
static void render(app_ctx_t*c,uint8_t*f) {(void)c;(void)f;}
static bool navigation_present(app_ctx_t*c,app_redraw_t redraw) {(void)c;if(redraw==APP_REDRAW_PAGE||redraw==APP_REDRAW_FULL)++navigation_presents;return false;}
static void home_enter(app_ctx_t*c) {c->leaf=0;enters++;home_enters++;}
static void home_render(app_ctx_t*c,uint8_t*f) {(void)f;rendered_leaf=c->leaf;home_renders++;}
static app_redraw_t touch(app_ctx_t*c,const cst836u_touch_t*t) {
    (void)t;touch_calls++;assert(c->pressed&&c->consumed);
    if(request_on_touch){c->request_app=&second;}
    if(menu_on_touch)c->request_menu=true;
    if(home_on_touch)c->request_return=true;
    return response;
}
static app_redraw_t gesture(app_ctx_t*c,const ui_gesture_event_t*e) {
    events[e->type]++;
    if(e->type==UI_GESTURE_CANCEL&&cancel_clobber) {c->request_app=NULL;c->request_menu=true;c->request_return=false;}
    if(e->type==UI_GESTURE_PRESS&&request_on_touch){c->request_app=&second;}
    if(e->type==UI_GESTURE_PRESS&&home_on_touch)c->request_return=true;
    return response;
}
static app_redraw_t key(app_ctx_t*c,int k) {keys[k]++;if(home_on_key)c->request_return=true;return APP_REDRAW_NONE;}
static app_redraw_t tick(app_ctx_t*c) {
    ticks++;tick_consumed[step]=c->consumed;
    if(request_on_tick)c->request_app=&second;
    if(menu_on_tick)c->request_menu=true;
    if(home_on_tick){c->request_return=true;home_on_tick=false;}
    return full_tick ? APP_REDRAW_FULL : APP_REDRAW_NONE;
}
static void reset(void) {
    pending_error=0;pmu_available=true;ota_pending=resume_pending=power_menu=false;
    pmu_sample=(pmu_snapshot_t){.present=true,.status_ok=true};
    accepted_slot=rejected_slot=failed_boot_draws=power_dialog_draws=power_dialog_taps=poweroffs=0;
    confirm_attempts=confirm_failures=boot_notices=0;reject_error=ESP_OK;
    cache_invalidations=0;
    navigation_presents=0;
    media_test=sd_font=saved_sd_font=false;media_lost=media_ready=builtin_opens=font_opens=probes=remounts=0;loss_step=-1;
    memset(mounted_steps,0,sizeof(mounted_steps));memset(present_steps,0,sizeof(present_steps));
    long_keys=0;
    home_on_touch=home_on_tick=home_on_key=start_second=false;
    home_enters=home_renders=0;rendered_leaf=-1;last_menu_leaf=-1;menu_background=NULL;
    idle_minutes=0;idle_locks=before_locks=0;background_busy=false;
    full_tick=lock_due=font_due=false;time_offset=0;time_step=10000;du_areas=gl_areas=0;
    memset(samples,0,sizeof(samples));memset(keys,0,sizeof(keys));memset(events,0,sizeof(events));memset(tick_consumed,0,sizeof(tick_consumed));
    sample_count=step=ticks=enters=exits=touch_calls=menus=highlights=restores=fulls=mode=0;
    request_on_touch=request_on_tick=menu_on_tick=menu_on_touch=cancel_clobber=false;response=APP_REDRAW_NONE;
    first=(app_desc_t){.title="first",.render=render,.on_enter=enter,.on_exit=leave,.on_touch=touch,.on_tick=tick,.on_key=key};
    second=(app_desc_t){.title="second",.render=render,.on_enter=enter};
}
static void add(int x,int y,int count,int error) {samples[sample_count++]=(sample_t){x,y,count,error};}
static void run_config(const app_loop_config_t *cfg) {if(!setjmp(done))app_loop_run(cfg);}
static void run(void) {app_loop_config_t cfg={.first_app=start_second?&second:&first};run_config(&cfg);}
static app_redraw_t consumed_return_tick(app_ctx_t*c) { if(step==0){c->leaf=7;c->request_app=&second;}else c->request_return=true;return APP_REDRAW_NONE; }
static app_redraw_t return_tick(app_ctx_t*c) { c->request_return=true; return APP_REDRAW_NONE; }
static app_redraw_t origin_tick(app_ctx_t*c) { c->leaf=7; if(step==0 && request_on_tick)c->request_app=&second; return APP_REDRAW_NONE; }
static void home_case(void) {
    reset();start_second=true;
    second=first;second.title="transfer";
    first.on_enter=home_enter;first.render=home_render;first.on_tick=NULL;first.on_touch=NULL;
}
int main(void) {
    {
        app_loop_config_t config={.first_app=&second,.reader_resume=true,.wake_notice_shown_us=10000};
        reset();reader_active=true;run_config(&config);
        assert(enters==1&&!exits&&!home_prewarms);
        reset();reader_active=false;second.on_exit=leave;run_config(&config);
        assert(enters==2&&exits==1&&home_prewarms==1);
        reset();home_prewarms=0;config.first_app=&first;config.reader_resume=false;run_config(&config);
        assert(enters==1&&!exits&&home_prewarms==1);
        reset();
        config.first_app = &second;
        config.reader_resume = true;
        reader_active = font_due = expect_reader_prepare = true;
        startup_home_prepares = startup_shelf_prepares = restored_reading_font = 0;
        add(0,0,0,0);add(0,0,0,0);
        run_config(&config);
        assert(enters==1 && !exits && startup_home_prepares==1 && startup_shelf_prepares==1 && restored_reading_font==1);
        expect_reader_prepare = false;
    }
    {
        app_ctx_t wake_ctx={0};app_desc_t wake_page={0};fulls=mode=0;resume_pending=true;
        app_present(&wake_ctx,&wake_page,APP_REDRAW_NONE);assert(resume_pending&&!fulls&&!mode);
        app_present(&wake_ctx,&wake_page,APP_REDRAW_PAGE);assert(!resume_pending&&fulls==1&&!mode);
        app_present(&wake_ctx,&wake_page,APP_REDRAW_PAGE);assert(fulls==1&&mode==1);
    }
    reset();ota_pending=true;failed_boot_draws=1;time_step=100000;
    add(0,0,0,ESP_ERR_INVALID_STATE);add(0,0,0,ESP_OK);run();
    assert(accepted_slot==1 && rejected_slot==0 && fulls==2 && !poweroffs);
    reset();ota_pending=true;failed_boot_draws=12;time_step=500000;
    for (int i=0;i<8;++i)add(0,0,0,ESP_OK);
    run();assert(!accepted_slot && rejected_slot==1 && poweroffs==1 && fulls==3);
    reset();ota_pending=true;time_step=500000;
    for (int i=0;i<8;++i)add(0,0,0,ESP_ERR_INVALID_STATE);
    run();assert(!accepted_slot && rejected_slot==1 && poweroffs==1 && fulls==1);
    reset();ota_pending=true;time_step=100000;confirm_failures=1;
    for (int i=0;i<9;++i)add(0,0,0,ESP_OK);
    run();assert(confirm_attempts==2 && accepted_slot==1 && !rejected_slot && !boot_notices);
    reset();ota_pending=true;time_step=100000;confirm_failures=12;
    for (int i=0;i<12;++i)add(0,0,0,ESP_OK);
    run();assert(confirm_attempts==3 && !accepted_slot && !rejected_slot && boot_notices==1 && !poweroffs);
    reset();ota_pending=true;time_step=500000;reject_error=ESP_ERR_INVALID_STATE;
    for (int i=0;i<8;++i)add(0,0,0,ESP_ERR_INVALID_STATE);
    run();assert(!confirm_attempts && rejected_slot==1 && boot_notices==1);

    reset();power_menu=media_test=true;first.on_media_lost=lost;time_step=2000000;
    mounted_steps[0]=mounted_steps[1]=present_steps[0]=present_steps[1]=true;
    add(0,0,0,0);add(0,0,0,0);add(0,0,0,0);add(224,566,1,0);add(0,0,0,0);run();
    assert(power_dialog_draws==1 && media_lost==1 && !power_dialog_taps && touch_calls==1);

    reset();idle_minutes=1;pmu_available=false;time_step=60000000;first.on_before_lock=before_lock;
    add(0,0,0,0);add(0,0,0,0);add(0,0,0,0);run();assert(!idle_locks&&!before_locks);
    reset();idle_minutes=1;pmu_sample.status_ok=false;time_step=60000000;first.on_before_lock=before_lock;
    add(0,0,0,0);add(0,0,0,0);add(0,0,0,0);run();assert(!idle_locks&&!before_locks);

    for (unsigned finished=0; finished<2; ++finished) {
        reset();
        setup_completed=finished;
        prepare_splash_draws=startup_home_prepares=startup_shelf_prepares=0;
        for (int i=0;i<6;++i) add(0,0,0,0);
        app_loop_config_t config={.first_app=&app_first_setup};
        run_config(&config);
        assert(prepare_splash_draws==finished && startup_home_prepares==finished &&
               startup_shelf_prepares==finished && enters==1);
    }
    setup_completed=false;

    // 切页只输出一次，取消回调不吞掉请求，重复点当前页不额外绘制。/ Present a transition once, retain its request across cancellation and avoid extra same-page rendering.
    reset();request_on_touch=true;second.present=navigation_present;
    add(100,400,1,0);add(0,0,0,0);run();assert(navigation_presents==1);
    reset();request_on_touch=cancel_clobber=true;first.on_touch=NULL;first.on_gesture=gesture;second.present=navigation_present;
    add(100,400,1,0);add(0,0,0,0);run();assert(navigation_presents==1);
    reset();start_second=request_on_touch=true;second.on_touch=touch;second.present=navigation_present;
    add(100,400,1,0);add(0,0,0,0);run();assert(navigation_presents==1);
    // 真实调度：闲置达到阈值、触摸/保持重置、后台阻塞和关闭；保存先于锁屏。
    // Real scheduler: timeout, input/hold reset, busy suspension, disabled mode and pre-lock saving.
    reset();idle_minutes=1;time_step=60000000;first.on_before_lock=before_lock;
    add(0,0,0,0);add(0,0,0,0);add(0,0,0,0);run();assert(idle_locks==2&&before_locks==2);
    reset();idle_minutes=1;time_step=30000000;first.on_before_lock=before_lock;
    add(0,0,0,0);add(100,400,1,0);add(100,400,1,0);add(0,0,0,0);add(0,0,0,0);run();assert(!idle_locks&&!before_locks);
    reset();idle_minutes=1;time_step=60000000;background_busy=true;first.prevent_idle_sleep=prevent_idle;
    add(0,0,0,0);add(0,0,0,0);add(0,0,0,0);run();assert(!idle_locks);
    reset();idle_minutes=1;time_step=30000000;first.prevent_idle_sleep=busy_until_two;first.on_before_lock=before_lock;
    add(0,0,0,0);add(0,0,0,0);add(0,0,0,0);add(0,0,0,0);run();assert(!idle_locks);
    reset();time_step=60000000;add(0,0,0,0);add(0,0,0,0);run();assert(!idle_locks);

    reset();add(100,400,1,0);add(110,400,1,0);add(0,0,0,0);run();
    assert(touch_calls==1&&ticks==3&&!tick_consumed[0]);
    reset();response=APP_REDRAW_AREA;add(100,400,1,0);run();assert(touch_calls==1&&tick_consumed[0]);
    reset();first.on_gesture=gesture;response=APP_REDRAW_AREA;add(100,400,1,0);add(0,0,0,0);run();
    assert(!touch_calls&&events[UI_GESTURE_PRESS]==1&&events[UI_GESTURE_TAP]==1&&tick_consumed[0]);
    reset();first.on_gesture=gesture;add(100,400,1,0);add(0,0,0,9);add(100,400,1,0);add(0,0,0,0);run();
    assert(events[UI_GESTURE_PRESS]==1&&events[UI_GESTURE_CANCEL]==1&&!events[UI_GESTURE_TAP]);
    reset();request_on_touch=true;menu_on_touch=true;add(100,400,1,0);run();assert(enters==2&&exits==1&&ticks==0&&!menus);
    reset();request_on_tick=true;menu_on_tick=true;add(0,0,0,0);run();assert(enters==2&&exits==1&&ticks==1&&!menus);
    reset();first.on_gesture=gesture;request_on_touch=true;cancel_clobber=true;add(100,400,1,0);run();
    assert(enters==2&&events[UI_GESTURE_CANCEL]==1&&!menus);
    reset();menu_on_tick=true;add(0,0,0,0);add(0,0,0,0);run();assert(menus==1&&ticks==1);
    reset();first.owns_keys=true;for(int k=0;k<3;k++){add(k*160+80,1500,1,0);add(0,0,0,0);}run();
    assert(keys[0]==1&&keys[1]==1&&keys[2]==1&&!menus&&fulls==1);
    reset();add(240,1500,1,0);add(0,0,0,0);add(400,1500,1,0);run();assert(keys[1]==1&&keys[2]==1&&!menus&&fulls==1);
    reset();add(650,1150,1,0);add(0,0,0,0);add(100,220,1,0);add(0,0,0,0);run();
    assert(highlights==1&&restores==1&&enters==2&&exits==1);
    reset();add(650,1150,1,0);add(0,0,0,0);add(100,220,1,0);add(550,220,1,0);add(100,220,1,0);add(0,0,0,0);run();
    assert(highlights==1&&restores==1&&enters==1&&!exits);
    reset();add(650,1150,1,0);add(0,0,0,0);add(100,220,1,0);add(0,0,0,9);run();assert(restores==1&&enters==1);
    reset();first.on_gesture=gesture;full_tick=true;add(100,400,1,0);add(0,0,0,0);run();
    assert(events[UI_GESTURE_CANCEL]==1&&!events[UI_GESTURE_TAP]);
    reset();first.on_gesture=gesture;font_due=true;time_offset=4000000;add(100,400,1,0);add(0,0,0,0);run();
    // 开机首帧前已加载保存字体，因此首个手势无需再被延迟字体切换取消。
    // The saved font is ready before the first frame, so the first gesture is no longer cancelled.
    assert(events[UI_GESTURE_PRESS]==1&&events[UI_GESTURE_TAP]==1&&font_opens==1);
    reset();first.owns_keys=true;add(650,1150,1,0);add(0,0,0,0);add(240,1500,1,0);add(0,0,0,0);add(400,1500,1,0);run();
    assert(!keys[1]&&keys[2]==1&&fulls==1&&menus==1);
    reset();add(650,1150,1,0);add(0,0,0,0);
    for(int i=0;i<3;i++){add(100,220,1,0);add(550,220,1,0);add(0,0,0,0);}run();
    assert(du_areas==6&&gl_areas==1);
    reset();time_step=1000000;add(650,1150,1,0);add(0,0,0,0);add(100,220,1,0);add(550,220,1,0);add(0,0,0,0);add(0,0,0,0);run();
    assert(du_areas==2&&gl_areas==1);
    reset();first.on_gesture=gesture;time_step=1000000;lock_due=true;
    add(100,400,1,0);add(100,400,1,0);add(100,400,1,0);add(0,0,0,0);run();
    assert(!lock_due&&events[UI_GESTURE_CANCEL]==1&&!events[UI_GESTURE_TAP]&&tick_consumed[2]);
    // Ordinary pages defer back until release and default a hold to Home.
    reset();first.defer_middle_short=true;add(240,1500,1,0);run();assert(!keys[1]);
    reset();first.defer_middle_short=true;add(240,1500,1,0);add(0,0,0,0);run();assert(keys[1]==1);
    reset();first.defer_middle_short=true;full_tick=true;
    add(240,1500,1,0);add(240,1500,1,0);add(0,0,0,0);run();assert(keys[1]==1);
    home_case();second.defer_middle_short=true;time_step=200000;
    for(int i=0;i<5;++i)add(240,1500,1,0);
    add(0,0,0,0);run();assert(!keys[1]&&home_enters==1);
    home_case();second.defer_middle_short=true;time_step=600000;
    add(240,1500,1,0);add(0,0,0,0);run();assert(!keys[1]&&home_enters==1);
    reset();first.defer_middle_short=true;time_step=200000;
    add(240,1500,1,0);add(80,1500,1,0);add(0,0,0,0);run();assert(!keys[0]&&!keys[1]);
    reset();first.defer_middle_short=true;
    add(240,1500,1,0);add(240,1500,2,0);add(0,0,0,0);run();assert(!keys[1]);
    reset();first.owns_keys=true;first.on_key_long=long_key;time_step=200000;
    add(240,1500,1,0);add(240,1500,1,0);add(240,1500,1,0);add(240,1500,1,0);add(240,1500,1,0);add(0,0,0,0);run();
    assert(keys[1]==1&&long_keys==1&&menus==1);
    reset();first.owns_keys=true;first.on_key_long=long_key;time_step=200000;
    add(240,1500,1,0);add(0,0,0,0);run();assert(keys[1]==1&&!long_keys&&!menus);
    reset();first.owns_keys=true;first.on_key_long=long_key;time_step=300000;
    add(240,1500,1,0);add(80,1500,1,0);add(240,1500,1,0);add(240,1500,1,0);run();assert(!long_keys);
    reset();first.owns_keys=true;first.on_key_long=long_key;time_step=300000;
    add(240,1500,1,0);add(0,0,0,9);add(240,1500,1,0);add(240,1500,1,0);run();assert(!long_keys);
    reset();first.owns_keys=true;first.on_key_long=long_key;time_step=1000000;lock_due=true;
    add(0,0,0,0);add(240,1500,1,0);add(240,1500,1,0);add(240,1500,1,0);add(0,0,0,0);run();assert(!lock_due&&!long_keys);
    home_case();home_on_tick=true;add(0,0,0,0);add(0,0,0,0);run();
    assert(exits==0&&home_enters==0&&menus==1&&last_menu_leaf==1&&menu_background==&second);
    assert(home_renders==0&&ticks==1&&fulls==1&&mode==1);
    home_case();home_on_tick=true;add(0,0,0,0);add(400,1500,1,0);add(0,0,0,0);run();
    assert(exits==0&&home_enters==0&&menus==1&&home_renders==0);
    home_case();home_on_touch=true;request_on_touch=true;menu_on_touch=true;add(100,400,1,0);run();
    assert(exits==0&&home_enters==0&&menus==1&&home_renders==0&&ticks==0);
    home_case();second.on_gesture=gesture;home_on_touch=true;cancel_clobber=true;response=APP_REDRAW_PAGE;add(100,400,1,0);run();
    assert(exits==0&&home_enters==0&&menus==1&&events[UI_GESTURE_CANCEL]==1&&home_renders==0);
    home_case();second.owns_keys=true;second.on_key_long=long_key;home_on_key=true;time_step=300000;
    add(240,1500,1,0);add(240,1500,1,0);add(240,1500,1,0);add(240,1500,1,0);run();
    assert(exits==0&&home_enters==0&&menus==1&&!long_keys&&ticks==0);
    reset();first.render=home_render;first.on_tick=origin_tick;second.on_tick=return_tick;second.on_exit=leave;
    add(0,0,0,0);add(650,1150,1,0);add(0,0,0,0);add(550,500,1,0);add(0,0,0,0);
    add(100,220,1,0);add(0,0,0,0);add(0,0,0,0);run();
    assert(exits==2&&enters==3&&last_menu_leaf==1&&menu_background==&first&&home_renders==1);
    reset();first.render=home_render;first.on_tick=origin_tick;second.on_tick=return_tick;second.on_exit=leave;
    add(0,0,0,0);add(650,1150,1,0);add(0,0,0,0);add(550,500,1,0);add(0,0,0,0);
    add(100,220,1,0);add(0,0,0,0);add(0,0,0,0);add(240,1500,1,0);add(0,0,0,0);run();
    assert(exits==2&&enters==3&&rendered_leaf==7&&home_renders==2);
    reset();request_on_tick=true;first.render=home_render;first.on_tick=origin_tick;second.on_tick=return_tick;second.on_exit=leave;
    add(0,0,0,0);add(0,0,0,0);run();
    assert(exits==2&&enters==3&&!menus&&home_renders==2&&rendered_leaf==7);
    reset();first.render=home_render;first.on_enter=home_enter;first.on_tick=origin_tick;second.on_tick=return_tick;second.on_exit=leave;
    add(0,0,0,0);add(650,1150,1,0);add(0,0,0,0);add(550,500,1,0);add(0,0,0,0);
    add(100,220,1,0);add(0,0,0,0);add(0,0,0,0);
    add(100,220,1,0);add(0,0,0,0);add(0,0,0,0);add(240,1500,1,0);add(0,0,0,0);run();
    assert(exits==4&&enters==5&&last_menu_leaf==1&&menu_background==&first&&home_renders==2&&rendered_leaf==7);
    reset();start_second=true;second.on_tick=origin_tick;second.on_exit=leave;second.on_enter=home_enter;second.render=home_render;first.on_tick=return_tick;
    add(0,0,0,0);add(650,1150,1,0);add(0,0,0,0);add(100,120,1,0);add(0,0,0,0);add(0,0,0,0);add(240,1500,1,0);add(0,0,0,0);run();
    assert(exits==2&&enters==3&&last_menu_leaf==1&&menu_background==&second&&home_renders==2&&rendered_leaf==7);
    reset();first.on_tick=consumed_return_tick;second.on_tick=return_tick;second.on_exit=leave;
    add(0,0,0,0);add(0,0,0,0);add(0,0,0,0);run();
    assert(exits==2&&enters==3&&menus==1&&last_menu_leaf==0&&menu_background==&first);
    // 拔卡先关资源再回退字体，取消本轮按键，持续无卡不重复通知。
    // Removal closes consumers before fallback, drops the current key and notifies only once.
    reset();media_test=sd_font=true;mounted_steps[0]=true;time_step=600000;first.on_media_lost=lost;
    add(0,0,0,0);add(80,1500,1,0);add(0,0,0,0);run();
    assert(media_lost==1&&loss_step==1&&builtin_opens==1&&!keys[0]&&fulls==2);
    // 后台页即使被菜单遮盖也释放资源，仍保留菜单视图。
    // A menu-covered page still releases resources and retains the menu view.
    reset();media_test=sd_font=true;mounted_steps[0]=true;time_step=600000;first.on_media_lost=lost;
    add(650,1150,1,0);add(0,0,0,0);add(0,0,0,0);run();
    assert(media_lost==1&&builtin_opens==1&&menus==2&&ticks==0);
    // 即使当前是内置字体，另一个缓存槽也可能引用卡；拔卡必须清空两槽再回退。
    // Even with a built-in active face, the other slot may use SD; purge both before fallback.
    reset();media_test=true;mounted_steps[1]=true;time_step=600000;first.on_media_lost=lost;
    add(0,0,0,0);add(0,0,0,0);add(0,0,0,0);run();
    assert(media_lost==1&&loss_step==2&&builtin_opens==1);
    // 首次无卡时后插卡应触发探测，挂载完成只通知页面一次。
    // First insertion after an empty boot probes, then notifies the active page once.
    reset();media_test=true;time_step=600000;first.on_media_ready=ready;
    present_steps[1]=present_steps[2]=present_steps[3]=true;
    mounted_steps[2]=mounted_steps[3]=true;
    add(0,0,0,0);add(0,0,0,0);add(0,0,0,0);add(0,0,0,0);run();
    assert(probes>=1&&media_ready==1&&!media_lost&&cache_invalidations>=1);
    // 手势和长按在拔卡边界取消，不能把旧按住状态变成新的动作。
    // Removal cancels gestures and holds without turning an old contact into another action.
    reset();media_test=true;mounted_steps[0]=true;time_step=600000;first.on_media_lost=lost;first.on_gesture=gesture;
    add(100,400,1,0);add(100,400,1,0);add(0,0,0,0);run();
    assert(media_lost==1&&events[UI_GESTURE_CANCEL]==1&&!events[UI_GESTURE_TAP]);
    reset();media_test=true;mounted_steps[0]=true;time_step=600000;first.on_media_lost=lost;first.owns_keys=true;first.on_key_long=long_key;
    add(240,1500,1,0);add(240,1500,1,0);add(240,1500,1,0);run();
    assert(media_lost==1&&keys[1]==1&&!long_keys);
    // 失效后不自动探测；显式恢复的挂载可重新加载保存字体并再次检测拔卡。
    // No automatic probing after invalidation; an explicit remount restores saved-font loading and loss detection.
    reset();media_test=sd_font=saved_sd_font=true;mounted_steps[0]=true;time_step=4000000;first.on_media_lost=lost;
    add(0,0,0,0);add(0,0,0,0);add(0,0,0,0);run();
    assert(media_lost==1&&builtin_opens==1&&!probes&&!font_opens);
    reset();media_test=sd_font=saved_sd_font=true;mounted_steps[0]=mounted_steps[2]=true;time_step=4000000;first.on_media_lost=lost;
    add(0,0,0,0);add(0,0,0,0);add(0,0,0,0);add(0,0,0,0);run();
    assert(media_lost==2&&builtin_opens==2&&!probes&&font_opens==1);
    // 插卡恢复必须在页面释放旧句柄且字体回退后，仅发起一次，成功通知页面。
    // Remount only after loss callbacks/font fallback, once per insertion, and notify on readiness.
    reset();media_test=sd_font=saved_sd_font=true;mounted_steps[0]=present_steps[0]=true;
    first.on_media_lost=lost;first.on_media_ready=ready;time_step=4000000;
    present_steps[2]=present_steps[3]=present_steps[4]=true;mounted_steps[4]=true;
    for(int i=0;i<5;++i)add(0,0,0,0);run();
    assert(media_lost==1&&remounts==1&&builtin_opens==1&&media_ready==1);
    // 即使再次检测前卡已插回，也必须先释放，不能跳到probe而永远卡在失效态。
    // Reinsertion already present at the loss poll must still close consumers before remount.
    reset();media_test=sd_font=saved_sd_font=true;mounted_steps[0]=true;first.on_media_lost=lost;
    time_step=4000000;for(int i=0;i<5;++i){present_steps[i]=true;add(0,0,0,0);}run();
    assert(media_lost==1&&remounts==1&&builtin_opens==1&&!probes);
    reset();idle_minutes=1;time_step=60000000;first.prepare_sleep=failing_prepare;
    add(0,0,0,0);add(0,0,0,0);add(0,0,0,0);run();assert(idle_locks==2&&before_locks==2&&!lock_confirmed);
    puts("app_loop: scheduler and idle-sleep scenarios passed");
    return 0;
}

/* 中文：硬件 BLE 与联网任务替身。/ English: Hardware BLE and online worker shims. */
const app_desc_t app_weread = { .title = "WeRead test" };
bool pico_online_busy(void) { return false; }

const pmu_snapshot_t *read_pico_pmu_get(void) { return &pmu_sample; }
void battery_history_observe(uint32_t at, int percent, unsigned millivolts, bool charging, bool ready) {
    (void)at; (void)percent; (void)millivolts; (void)charging; (void)ready;
}

esp_err_t app_settings_take_save_error(void){return ESP_OK;}
void app_settings_wallpaper_media_ready(void){}
void app_settings_trace_storage(const char *stage){(void)stage;}
void ui_nav_notice_show(const char *text,int64_t now){
    (void)now;if (strstr(text,"固件启动未确认")) ++boot_notices;
}
bool ui_nav_notice_tick(int64_t now){(void)now;return false;}
void ui_nav_status(uint8_t *fb){(void)fb;}
unsigned ui_nav_draw_revision(void){return 0;}

#include "operation_log.h"
int app_index_of(const app_desc_t *app){return app==&first?0:app==&second?1:-1;}
void operation_log_event(operation_log_event_t type,int a,int b,int c,int d,int e){(void)type;(void)a;(void)b;(void)c;(void)d;(void)e;}
void operation_log_finish(void){}
void operation_log_poll(bool safe){(void)safe;}
void operation_log_sample(const cst836u_touch_t *touch,esp_err_t error,bool pressed,bool released,bool reader){(void)touch;(void)error;(void)pressed;(void)released;(void)reader;}

esp_err_t app_settings_load_status(void){return ESP_OK;}
void app_settings_trace_storage_result(const char *stage,esp_err_t error){(void)stage;(void)error;}
void app_lock_set_save_confirmed(bool confirmed){lock_confirmed=confirmed;}
esp_err_t app_enter_host_sleep_ex(app_sleep_mode_t mode,bool discard_unsaved){(void)discard_unsaved;return app_enter_host_sleep(mode);}
esp_err_t app_restart_host_ex(bool discard_unsaved){(void)discard_unsaved;return app_restart_host();}
esp_err_t read_pico_sd_flush(void){return ESP_OK;}
void ui_power_dialog_set_unsaved(bool unsaved,bool restart){(void)unsaved;(void)restart;}

#include "book/storage_maintenance.h"
static bool records_media_ready;
void record_store_media(bool ready){records_media_ready=ready;}
bool record_store_ready(void){return records_media_ready;}
uint32_t record_store_media_epoch(void){return 1;}
bool book_epub_metadata_warm_tick(int64_t now_ms,uint32_t media){(void)now_ms;(void)media;return false;}
esp_err_t storage_maintenance_run(storage_maintenance_result_t *result){*result=(storage_maintenance_result_t){0};return ESP_OK;}
