/*
 * SPDX-License-Identifier: Apache-2.0
 * 中文：验证真实水波纹组件的 16 带、37 相、四向映射和失败后旧帧基准。
 * English: Exercise the real water-turn engine's 16 bands, 37 phases, four directions and failure baseline.
 */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "e0470_page_turn.h"
#include "e0470_epaper_waveform.h"

#define WIDTH 1216
#define HEIGHT 684
#define FB_BYTES ((WIDTH * HEIGHT) / 2)
static uint8_t front[FB_BYTES], back[FB_BYTES], diff[WIDTH * HEIGHT];
static bool dirty_lines[HEIGHT];
static uint8_t dirty_columns[WIDTH / 2];
static const EpdWaveformPhases gl = {.phases = 37, .luts = (const uint8_t*)"x"};
const EpdWaveform E0470_WAVEFORM = {.id = 1};
const EpdWaveform E0470_APPLY_WAVEFORM = {.id = 2};
const EpdWaveform E0470_FULL_WAVEFORM = {.id = 5};
static const EpdWaveformPhases full_phases = {.phases = 48, .luts = (const uint8_t*)"f"};
static enum EpdRotation rotation;
static e0470_turn_dir_t direction;
static bool check_direction = true;
static bool require_line_phase;
static const uint8_t* const* staged_luts;
static const int8_t* staged_lines;
static const int *staged_x0, *staged_x1;
static const int8_t* staged_bands;
static int staged_count;
static const EpdRect* staged_covers;
static const int8_t* staged_cover_phases;
static int staged_cover_count, staged_cover_phase;
static int scans, fail_at, differences, powerons;
static bool region_test, nav_test, nav_changed;
static bool body_clean, body_only_clean, nav_clean, cover_clean, departure_clean, departure_partial;
static bool midtone_clean;
static EpdRect expected_art;
static const EpdWaveform soft_wave={.id=3},art_wave={.id=4};
static const EpdWaveformPhases soft_phases={.phases=37,.luts=(const uint8_t*)"s"},art_phases={.phases=37,.luts=(const uint8_t*)"a"};
static int64_t now_us;
int water_test_alloc_fail;

int e0470_phase_action(const EpdWaveformPhases *phases, int frame, int to, int from) {
    if (phases == &full_phases) { assert(to >= 6 && to <= 10 && from < 15 && to != from); return frame % 3; }
    assert(phases == &gl && to == 15 && from == 15);
    return frame == 23 ? 2 : 0;
}

#ifdef IFINK_NAV_HEATMAP_WHITE
static EpdRect staged_white_area;
static const uint8_t *staged_white;
static unsigned white_overlays;

void epd_set_white_phase_overlay(EpdRect area, const uint8_t *mask) {
    staged_white_area = area;
    staged_white = mask;
}
#endif

int epd_width(void) { return WIDTH; }
int epd_height(void) { return HEIGHT; }
enum EpdRotation epd_get_rotation(void) { return rotation; }
EpdRect epd_full_screen(void) { return (EpdRect){0, 0, WIDTH, HEIGHT}; }
void epd_poweron(void) { ++powerons; }
int64_t esp_timer_get_time(void) { return now_us; }
void esp_rom_delay_us(uint32_t us) { now_us += us; }
const EpdWaveformPhases* e0470_waveform_phases(const EpdWaveform* waveform, int mode) {
    if(waveform==&E0470_FULL_WAVEFORM){assert(mode==MODE_GL16||mode==MODE_GC16);return &full_phases;}
    assert(mode == MODE_GL16);
    if(waveform==&soft_wave)return &soft_phases;
    if(waveform==&art_wave)return &art_phases;
    assert(waveform==&E0470_WAVEFORM);return &gl;
}
void epd_build_1ppB_lut_1k(uint8_t* lut, const EpdWaveformPhases* phases, int frame) {
    assert((phases==&gl||phases==&soft_phases||phases==&art_phases||phases==&full_phases)&&frame>=0&&frame<phases->phases);
    memset(lut,frame+(phases==&soft_phases?100:phases==&art_phases?150:phases==&full_phases?200:0),1024);
}
EpdRect epd_difference_image_cropped(const uint8_t* to, const uint8_t* from, EpdRect area,
                                      uint8_t* difference, bool* lines, uint8_t* columns) {
    assert(to == front && from == back && difference == diff && lines == dirty_lines && columns == dirty_columns);
    assert(area.x >= 0 && area.y >= 0 && area.x + area.width <= WIDTH &&
           area.y + area.height <= HEIGHT && area.width > 0 && area.height > 0);
    ++differences;
    return area;
}
void epd_clear_phase_luts(void) {
    staged_luts = NULL;
    staged_lines = NULL;
    staged_x0 = staged_x1 = NULL;
    staged_bands = NULL;
    staged_count = 0;
    staged_covers = NULL;
    staged_cover_phases = NULL;
    staged_cover_count = 0;
#ifdef IFINK_NAV_HEATMAP_WHITE
    staged_white = NULL;
#endif
}
void epd_set_line_phase_luts(const uint8_t* const* luts, const int8_t* lines) {
    epd_clear_phase_luts();
    staged_luts = luts;
    staged_lines = lines;
}
void epd_set_col_phase_luts(const uint8_t* const* luts, const int* x0, const int* x1,
                            const int8_t* phases, int count) {
    epd_clear_phase_luts();
    staged_luts = luts;
    staged_x0 = x0;
    staged_x1 = x1;
    staged_bands = phases;
    staged_count = count;
}
void epd_set_col_phase_rects(const EpdRect* rects, const int8_t* phases, int count) {
    staged_covers = rects;
    staged_cover_phases = phases;
    staged_cover_count = count;
    staged_cover_phase = count ? phases[0] : -1;
}
static void physical_to_logical(int px, int py, int* lx, int* ly) {
    switch (rotation) {
        case EPD_ROT_LANDSCAPE: *lx = px; *ly = py; break;
        case EPD_ROT_PORTRAIT: *lx = py; *ly = WIDTH - px - 1; break;
        case EPD_ROT_INVERTED_LANDSCAPE: *lx = WIDTH - px - 1; *ly = HEIGHT - py - 1; break;
        case EPD_ROT_INVERTED_PORTRAIT: *lx = HEIGHT - py - 1; *ly = px; break;
    }
}
enum EpdDrawError epd_draw_base(EpdRect area, const uint8_t* data, EpdRect crop,
                                 enum EpdDrawMode mode, int temperature, const bool* lines,
                                 const uint8_t* columns, const EpdWaveform* waveform) {
    assert(area.width == WIDTH && crop.height == HEIGHT && data == diff);
    assert(mode == (MODE_PACKING_1PPB_DIFFERENCE | MODE_DU) && temperature == 25);
    assert(lines == dirty_lines && columns == dirty_columns && waveform == &E0470_APPLY_WAVEFORM);
    assert(staged_luts && (staged_lines != NULL) != (staged_bands != NULL));
    int tick = scans++;
#ifdef IFINK_NAV_HEATMAP_WHITE
    if (staged_white) {
        assert(tick == 23);
        assert(staged_white_area.x == 544 && staged_white_area.y == 522 &&
               staged_white_area.width == 8 && staged_white_area.height == 12);
        for (int y = 522; y < 534; ++y) {
            for (int x = 544; x < 552; ++x) {
                unsigned packed = staged_white[(y - 522) * 2 + (x - 544) / 4];
                unsigned expected = ((x == 547 && y == 533) || (x == 550 && y == 530)) ? 2 : 0;
                assert(((packed >> (2 * (x & 3))) & 3u) == expected);
            }
        }
        ++white_overlays;
    }
#endif
    if(nav_test){
        if (midtone_clean) {
            assert(staged_cover_count==2 && staged_cover_phases[0]!=staged_cover_phases[1]);
            const EpdRect r=staged_covers[1];
            assert(r.x==800&&r.y==482&&r.width==224&&r.height==161);
            const uint32_t *lut=(const uint32_t *)staged_luts[staged_cover_phases[1]];
            assert(lut[8*16]==(unsigned)(tick%3) && lut[8*16+8]==0);
            assert(lut[8*16+15]==((const uint32_t *)staged_luts[1])[8*16+15]);
        } else if (cover_clean) {
            assert(staged_cover_count==2 && staged_cover_phase==3);
            EpdRect first=staged_covers[0], second=staged_covers[1];
            assert(first.x==160 && first.y==527 && first.width==208 && first.height==130);
            assert(second.x==448 && second.y==267 && second.width==176 && second.height==131);
            const uint8_t* cover=staged_luts[staged_cover_phase];
            for (int i=0;i<512;++i) assert(cover[i]==tick+200);
            assert(!memcmp(cover+512,staged_luts[1]+512,512));
        } else if (departure_clean) {
            assert(staged_cover_count==(departure_partial?1:2) && staged_cover_phase==(departure_partial?2:3));
            if (!departure_partial) {
                EpdRect capsule=staged_covers[0];
#ifdef IFINK_NAV_SHELF_EDGES
                assert(capsule.x==48 && capsule.y==340 && capsule.width==80 && capsule.height==312);
#else
                assert(capsule.x==48 && capsule.y==344 && capsule.width==80 && capsule.height==304);
#endif
            }
            EpdRect prior=staged_covers[staged_cover_count-1];
#ifdef IFINK_NAV_SHELF_EDGES
            if (departure_partial)
                assert(prior.x==1104 && prior.y==523 && prior.width==32 && prior.height==138);
            else
                assert(prior.x==144 && prior.y==523 && prior.width==240 && prior.height==138);
#else
            assert(prior.x==144 && prior.y==527 && prior.width==224 && prior.height==130);
#endif
            const uint8_t* lut=staged_luts[staged_cover_phase];
            for(int to=0;to<16;++to)for(int from=0;from<16;++from){
                unsigned entry=(to*16+from)*4;
                bool use_regular = from==15;
#ifdef IFINK_NAV_SHELF_EDGES
                use_regular = use_regular && to<15;
#endif
                int value=use_regular ? (tick<37 ? tick+150 : 0) : tick+200;
                for(unsigned i=0;i<4;++i)assert(lut[entry+i]==value);
            }
        } else assert(!staged_cover_count);
        assert(staged_count>=1&&staged_count<=5);
        int next=departure_partial?144:0;
        for(int b=0;b<staged_count;++b){
            assert(staged_x0[b]==next&&!(staged_x0[b]&15)&&staged_x1[b]>next&&!(staged_x1[b]&15));
            next=staged_x1[b];
            for(int x=staged_x0[b];x<staged_x1[b];++x){
                int expected=x>=1136?(nav_changed||nav_clean?2:-1):
                    x>=expected_art.y&&x<expected_art.y+expected_art.height?1:0;
                bool complete=expected==2?nav_clean:body_clean&&(!body_only_clean||expected==1);
                int limit=complete?48:37;
                int phase=tick;
                int selected=staged_bands[b];
                if(expected<0)assert(selected==-1);
                else {
                    assert(selected==expected);
                    int value=phase>=limit?0:phase+(complete?200:expected==0?100:150);
                    assert(staged_luts[selected][4]==value);
                    if(expected==2){
                        // 普通刷新保持等灰，清理轮保留完整表。/ Hold equal grays on ordinary updates; retain the full table during cleanup.
                        for(int to=0;to<16;++to)for(int from=0;from<16;++from)
                            for(int byte=0;byte<4;++byte)
                                assert(staged_luts[selected][4*(to*16+from)+byte]==(to==from&&!nav_clean?0:value));
                    }
                }
            }
        }
        assert(next==(departure_partial?1136:1216));
        if (departure_partial) {
            for (int x=0;x<WIDTH;x+=2)
                assert(columns[x/2]==(x>=144&&x<1136?0xff:0));
        }
        for(int y=0;y<HEIGHT;++y)assert(lines[y]);
        return fail_at==scans?EPD_DRAW_OTHER_ERROR:EPD_DRAW_SUCCESS;
    }
    if(region_test){
        assert(staged_count==3&&staged_bands[0]==0&&staged_bands[1]==1&&staged_bands[2]==0);
        assert(staged_x0[0]==0&&staged_x1[2]==1216&&staged_x0[1]==128&&staged_x1[1]==1056);
        assert(staged_luts[0][0]==tick&&staged_luts[1][0]==tick);
        for(int y=0;y<HEIGHT;++y)assert(lines[y]);
        return fail_at==scans?EPD_DRAW_OTHER_ERROR:EPD_DRAW_SUCCESS;
    }
    int active = 0;
    bool phase_seen[37] = {0};
    int px = -1, py = -1;
    if (staged_lines) {
        for (int y = 0; y < HEIGHT; ++y) {
            int p = staged_lines[y];
            if (p < 0) continue;
            assert(p < 37 && staged_luts[p][0] == p);
            if (!phase_seen[p]) { phase_seen[p] = true; ++active; }
            if (px < 0) { px = WIDTH / 2; py = y; }
        }
    } else {
        assert(!require_line_phase);
        assert(staged_count == 16);
        for (int b = 0; b < staged_count; ++b) {
            int p = staged_bands[b];
            if (p < 0) continue;
            assert(p < 37 && staged_luts[p][0] == p);
            assert(staged_x0[b] >= 0 && staged_x1[b] <= WIDTH && staged_x1[b] > staged_x0[b]);
            if (!phase_seen[p]) { phase_seen[p] = true; ++active; }
            if (px < 0) { px = (staged_x0[b] + staged_x1[b]) / 2; py = HEIGHT / 2; }
        }
    }
    int expected = 0;
    for (int b = 0; b < 16; ++b) if (tick - b >= 0 && tick - b < 37) ++expected;
    assert(active == expected);
    if (tick == 0 && check_direction) {
        int lx, ly;
        physical_to_logical(px, py, &lx, &ly);
        int coord = direction <= E0470_TURN_RTL ? lx : ly;
        int span = direction <= E0470_TURN_RTL ?
            ((rotation & 1) ? HEIGHT : WIDTH) : ((rotation & 1) ? WIDTH : HEIGHT);
        if (direction == E0470_TURN_LTR || direction == E0470_TURN_TTB) assert(coord < span / 4);
        else assert(coord > span * 3 / 4);
    }
    now_us += 7000;
    return fail_at == scans ? EPD_DRAW_OTHER_ERROR : EPD_DRAW_SUCCESS;
}

static void paint_nav(uint8_t *fb,int active){
    for(int y=1136;y<1216;++y)for(int x=0;x<684;++x){
        int px=y,py=683-x,gray=x/171==active?15:8;
        size_t offset=((size_t)py*WIDTH+px)/2;
        int shift=(px&1)?4:0;
        fb[offset]=(uint8_t)((fb[offset]&~(15u<<shift))|(gray<<shift));
    }
}

#ifdef IFINK_NAV_HEATMAP_WHITE
static void paint_pixel(uint8_t *frame, int x, int y, unsigned gray) {
    uint8_t *byte = frame + ((size_t)(HEIGHT - x - 1) * WIDTH + y) / 2;
    unsigned shift = 4 * (y & 1);
    *byte = (*byte & ~(15u << shift)) | (gray << shift);
}

static enum EpdDrawError heatmap_page(EpdiyHighlevelState *hl, int failure_phase) {
    scans = differences = 0;
    fail_at = failure_phase;
    return e0470_update_navigation_regions(hl, (EpdRect){0, 0, 684, 1216}, expected_art,
        (EpdRect){0, 1136, 684, 80}, &soft_wave, &art_wave, &art_wave, false);
}

static void capture_heatmap_fixture(EpdiyHighlevelState *hl) {
    memset(back, 0xff, sizeof(back));
    paint_pixel(back, 150, 547, 3); // stays white in both target pages
    paint_pixel(back, 151, 548, 3); // ink on the second page
    paint_pixel(back, 152, 549, 3); // ink on the first page
    paint_pixel(back, 153, 550, 7); // stays white in both target pages
    paint_pixel(back, 155, 548, 0); // the gap between cells
    paint_pixel(back, 158, 547, 8); // a light gray cell
    paint_pixel(back, 159, 548, 3); // changed by a prior partial draw
    e0470_capture_home_heatmap(hl, (EpdRect){150, 547, 4, 4}, 8, 10, 2, 1);
    memset(front, 0xff, sizeof(front));
    paint_pixel(front, 152, 549, 4);
}

static void test_heatmap_white(EpdiyHighlevelState *hl) {
    nav_changed = false;
    capture_heatmap_fixture(hl);
    assert(heatmap_page(hl, 0) == EPD_DRAW_SUCCESS && scans == 37 && differences == 1);
    assert(!white_overlays);
    paint_pixel(back, 159, 548, 4);
    paint_pixel(front, 151, 548, 4);
    paint_pixel(front, 152, 549, 15);
    assert(heatmap_page(hl, 0) == EPD_DRAW_SUCCESS && scans == 37 && differences == 1);
    assert(white_overlays == 1 && !memcmp(front, back, sizeof(back)));
    assert(heatmap_page(hl, 0) == EPD_DRAW_SUCCESS && scans == 37 && white_overlays == 1);

    capture_heatmap_fixture(hl);
    assert(heatmap_page(hl, 13) == EPD_DRAW_OTHER_ERROR && scans == 13);
    assert(memcmp(front, back, sizeof(back)) && white_overlays == 1);
    assert(heatmap_page(hl, 0) == EPD_DRAW_SUCCESS && scans == 37 && white_overlays == 1);
    assert(heatmap_page(hl, 0) == EPD_DRAW_SUCCESS && scans == 37 && white_overlays == 1);

    water_test_alloc_fail = 1;
    capture_heatmap_fixture(hl);
    water_test_alloc_fail = 0;
    assert(heatmap_page(hl, 0) == EPD_DRAW_SUCCESS && heatmap_page(hl, 0) == EPD_DRAW_SUCCESS);
    assert(scans == 37 && white_overlays == 1);
    puts("heatmap white: targeted equal-white pixels; one existing phase; one-shot, failure and allocation fallback passed");
}
#endif

int main(void) {
    EpdiyHighlevelState hl = {front, back, diff, dirty_lines, dirty_columns};
    for (int rot = 0; rot < 4; ++rot) for (int dir = 0; dir < 4; ++dir) {
        rotation = (enum EpdRotation)rot;
        direction = (e0470_turn_dir_t)dir;
        memset(front, 0x24, sizeof(front));
        memset(back, 0xFF, sizeof(back));
        scans = differences = powerons = fail_at = 0;
        now_us = 0;
        EpdRect logical = (rot & 1) ? (EpdRect){0, 0, HEIGHT, WIDTH} :
                                      (EpdRect){0, 0, WIDTH, HEIGHT};
        assert(e0470_page_turn(&hl, logical, direction) == EPD_DRAW_SUCCESS);
        assert(scans == 52 && differences == 1 && powerons == 1);
        assert(!memcmp(back, front, sizeof(back)) && now_us >= 1092000);
        // 真实阅读页保留页眉和底栏；裁剪区同样必须覆盖全部 16 带。
        // The actual reader leaves header and footer outside the crop; all 16 bands must still run.
        EpdRect reader = {0, 160, logical.width, logical.height - 288};
        memset(back, 0xFF, sizeof(back));
        scans = differences = 0;
        check_direction = false;
        assert(e0470_page_turn(&hl, reader, direction) == EPD_DRAW_SUCCESS);
        assert(scans == 52 && differences == 1);
        // 全屏阅读保留状态栏时从第 80 行开始，水波纹仍要覆盖整个正文。
        // Full-screen reading keeps the status row at y=80 while animating the remaining body.
        EpdRect fullscreen_reader = {0, 80, logical.width, logical.height - 80};
        memset(back, 0xFF, sizeof(back));
        scans = differences = 0;
        assert(e0470_page_turn(&hl, fullscreen_reader, direction) == EPD_DRAW_SUCCESS);
        assert(scans == 52 && differences == 1);
        check_direction = true;
        memset(back, 0xFF, sizeof(back));
        scans = differences = 0;
        fail_at = 13;
        assert(e0470_page_turn(&hl, logical, direction) == EPD_DRAW_OTHER_ERROR);
        assert(scans == 13 && differences == 1);
        for (size_t i = 0; i < sizeof(back); ++i) assert(back[i] == 0xFF);
    }
    // 实际横屏正文尺寸，双方向逐行驱动，页眉和页脚基准保持原样。
    // Actual landscape body sizes use line phases in both directions and preserve the header/footer baseline.
    require_line_phase = true;
    check_direction = false;
    const EpdRect landscape_bodies[] = {{0,56,1216,564}, {0,56,1216,619}, {0,0,1216,684}};
    for (int inverted = 0; inverted < 2; ++inverted) {
        rotation = inverted ? EPD_ROT_INVERTED_LANDSCAPE : EPD_ROT_LANDSCAPE;
        for (int dir = E0470_TURN_TTB; dir <= E0470_TURN_BTT; ++dir) {
            direction = (e0470_turn_dir_t)dir;
            for (unsigned i = 0; i < sizeof(landscape_bodies) / sizeof(landscape_bodies[0]); ++i) {
                EpdRect body = landscape_bodies[i];
                memset(back, 0xff, sizeof(back));
                scans = differences = fail_at = 0;
                assert(e0470_page_turn(&hl, body, direction) == EPD_DRAW_SUCCESS);
                assert(scans == 52 && differences == 1);
                for (int y = 0; y < HEIGHT; ++y) {
                    const int logical_y = inverted ? HEIGHT - 1 - y : y;
                    const uint8_t expected = logical_y >= body.y && logical_y < body.y + body.height
                        ? 0x24 : 0xff;
                    for (int x = 0; x < WIDTH / 2; ++x) assert(back[y * WIDTH / 2 + x] == expected);
                }
            }
        }
    }
    require_line_phase = false;
    region_test=true;rotation=EPD_ROT_INVERTED_PORTRAIT;
    for(int fail=0;fail<2;++fail){
        scans=differences=0;fail_at=fail?13:0;memset(back,0xff,sizeof(back));
        assert(e0470_update_regions(&hl,(EpdRect){0,0,684,1216},(EpdRect){0,128,684,928},&E0470_WAVEFORM,&E0470_WAVEFORM,MODE_GL16)==(fail?EPD_DRAW_OTHER_ERROR:EPD_DRAW_SUCCESS));
        assert(scans==(fail?13:37)&&differences==1);
        if(fail){for(size_t i=0;i<sizeof(back);++i)assert(back[i]==0xff);}else assert(!memcmp(front,back,sizeof(back)));
    }
    region_test=false;nav_test=true;rotation=EPD_ROT_INVERTED_PORTRAIT;
    EpdRect arts[]={{0,128,684,928},{0,32,684,1088},{0,0,684,1216}};
    // 四主页正文、封面和底栏同步37相，未变化底栏像素保持。/ Body, covers and footer share37 synchronous phases, holding equal footer pixels.
    for(int a=0;a<3;++a)for(int from=0;from<4;++from)for(int to=0;to<4;++to){
        expected_art=arts[a];nav_changed=from!=to;
        memset(back,0xff,sizeof(back));memset(front,0x24,sizeof(front));paint_nav(back,from);paint_nav(front,to);
        scans=differences=fail_at=0;
        assert(e0470_update_navigation_regions(&hl,(EpdRect){0,0,684,1216},expected_art,(EpdRect){0,1136,684,80},&soft_wave,&art_wave,&art_wave,false)==EPD_DRAW_SUCCESS);
        assert(scans==37&&differences==1&&!memcmp(front,back,sizeof(back)));
    }
    const EpdRect covers[]={{27,151,130,217},{286,439,131,192}};
    EpdRect full_page={0,0,684,1216}, footer={0,1136,684,80};
    expected_art=arts[0];nav_changed=false;cover_clean=true;
    memcpy(back,front,sizeof(back));scans=differences=fail_at=0;
    assert(e0470_update_cover_regions(&hl,full_page,expected_art,footer,&soft_wave,&art_wave,
                                      &art_wave,false,covers,2)==EPD_DRAW_SUCCESS);
    assert(scans==48&&differences==1&&!staged_cover_count&&!memcmp(front,back,sizeof(back)));
    scans=differences=0;
    EpdRect outside={27,1120,130,60};
    assert(e0470_update_cover_regions(&hl,full_page,expected_art,footer,&soft_wave,&art_wave,
                                      &art_wave,false,&outside,1)==EPD_DRAW_INVALID_CROP);
    assert(!scans&&!differences);
    cover_clean=false;
    midtone_clean=true;nav_changed=false;expected_art=arts[1];
    scans=differences=fail_at=0;
    assert(e0470_update_midtone_cover(&hl,full_page,expected_art,footer,&soft_wave,&art_wave,&art_wave,
                                    false,covers,1,false,(EpdRect){41,792,161,236})==EPD_DRAW_SUCCESS);
    assert(scans==48&&differences==1&&!staged_cover_count&&!memcmp(front,back,sizeof(back)));
    midtone_clean=false;expected_art=arts[0];
    departure_clean=true;nav_changed=true;
    EpdRect old_content[]={{36,60,304,64},covers[0]};
    memset(back,0x26,sizeof(back));memset(front,0xff,sizeof(front));
    paint_nav(back,1);paint_nav(front,2);scans=differences=0;
    assert(e0470_update_content_departure(&hl,full_page,expected_art,footer,&soft_wave,&art_wave,
                                          &art_wave,false,old_content,2)==EPD_DRAW_SUCCESS);
    assert(scans==48&&differences==1&&!staged_cover_count&&!memcmp(front,back,sizeof(back)));
    scans=differences=0;fail_at=13;memset(back,0x26,sizeof(back));
    assert(e0470_update_content_departure(&hl,full_page,expected_art,footer,&soft_wave,&art_wave,
                                          &art_wave,false,old_content,2)==EPD_DRAW_OTHER_ERROR);
    assert(scans==13&&differences==1);
    for(size_t i=0;i<sizeof(back);++i)assert(back[i]==0x26);
    departure_partial=true;
    expected_art=(EpdRect){0,144,684,992};
    scans=differences=fail_at=0;
#ifdef IFINK_NAV_SHELF_EDGES
    EpdRect lower_edge = {27,1112,130,24};
    const EpdRect *last_cover = &lower_edge;
#else
    const EpdRect *last_cover = covers;
#endif
    assert(e0470_update_content_departure(&hl,expected_art,expected_art,(EpdRect){0},&soft_wave,&art_wave,
                                          NULL,false,last_cover,1)==EPD_DRAW_SUCCESS);
    assert(scans==48&&differences==1);
    for(int y=0;y<HEIGHT;++y)for(int x=0;x<WIDTH;x+=2) {
        size_t at=((size_t)y*WIDTH+x)/2;
        assert(back[at]==(x>=144&&x<1136?front[at]:0x26));
    }
    departure_clean=departure_partial=false;
    // 恢复底栏：即便两帧完全相同也完整驱动底栏；正文保持原序列。
    // Reentry forces only the footer into the full waveform, even with identical frames.
    nav_clean=true;expected_art=arts[0];nav_changed=false;
    memcpy(back,front,sizeof(back));scans=differences=fail_at=0;
    assert(e0470_update_navigation_regions(&hl,(EpdRect){0,0,684,1216},expected_art,(EpdRect){0,1136,684,80},&soft_wave,&art_wave,&art_wave,true)==EPD_DRAW_SUCCESS);
    assert(scans==48&&differences==1&&!memcmp(front,back,sizeof(back)));
    body_clean=true;expected_art=(EpdRect){0,0,684,1216};
    for(int from=0;from<4;++from)for(int to=0;to<4;++to){
        nav_changed=from!=to;memset(front,0x24,sizeof(front));memset(back,0xff,sizeof(back));
        paint_nav(back,from);paint_nav(front,to);scans=differences=fail_at=0;
        assert(e0470_update_navigation_clean(&hl,(EpdRect){0,0,684,1216},(EpdRect){0,1136,684,80})==EPD_DRAW_SUCCESS);
        assert(scans==48&&differences==1&&!memcmp(front,back,sizeof(back)));
    }
    body_only_clean=true;nav_clean=false;
    expected_art=(EpdRect){0,64,684,1072};
    for (int failure=0;failure<2;++failure) {
        memset(front,0x24,sizeof(front));memset(back,0xff,sizeof(back));
        paint_nav(back,1);paint_nav(front,2);nav_changed=true;
        scans=differences=0;fail_at=failure?13:0;
        assert(e0470_update_navigation_body_clean(&hl,full_page,expected_art,footer,&soft_wave,&art_wave)
            ==(failure?EPD_DRAW_OTHER_ERROR:EPD_DRAW_SUCCESS));
        assert(scans==(failure?13:48)&&differences==1);
        if(!failure)assert(!memcmp(front,back,sizeof(back)));
    }
    body_clean=body_only_clean=false;nav_clean=true;
    expected_art=arts[0];nav_changed=true;
    memset(front,0x24,sizeof(front));memset(back,0xff,sizeof(back));scans=differences=0;fail_at=13;
    assert(e0470_update_navigation_regions(&hl,(EpdRect){0,0,684,1216},expected_art,(EpdRect){0,1136,684,80},&soft_wave,&art_wave,&art_wave,true)==EPD_DRAW_OTHER_ERROR);
    assert(scans==13&&differences==1);for(size_t i=0;i<sizeof(back);++i)assert(back[i]==0xff);
    nav_clean=false;
    scans=differences=fail_at=0;water_test_alloc_fail=1;
    assert(e0470_update_navigation_regions(&hl,(EpdRect){0,0,684,1216},expected_art,(EpdRect){0,1136,684,80},&soft_wave,&art_wave,&art_wave,false)==EPD_DRAW_NO_PHASES_AVAILABLE);
    assert(!scans&&!differences);water_test_alloc_fail=0;
    EpdRect invalid_nav[]={{0,1135,684,81},{0,1136,684,64},{1,1136,683,80},{0,0,0,0}};
    for(size_t i=0;i<sizeof(invalid_nav)/sizeof(invalid_nav[0]);++i){
        assert(e0470_update_navigation_regions(&hl,(EpdRect){0,0,684,1216},expected_art,invalid_nav[i],&soft_wave,&art_wave,&art_wave,false)==EPD_DRAW_INVALID_CROP);
        assert(!scans&&!differences);
    }
    for(size_t i=0;i<sizeof(back);++i)assert(back[i]==0xff);
#ifdef IFINK_NAV_HEATMAP_WHITE
    test_heatmap_white(&hl);
#endif
    nav_test=false;
    e0470_page_turn_release();
    memset(back, 0xFF, sizeof(back));
    scans = differences = 0;
    fail_at = 0;
    water_test_alloc_fail = 1;
    assert(e0470_page_turn(&hl, (EpdRect){0, 0, HEIGHT, WIDTH}, E0470_TURN_LTR) ==
           EPD_DRAW_NO_PHASES_AVAILABLE);
    assert(scans == 0 && differences == 0);
    for (size_t i = 0; i < sizeof(back); ++i) assert(back[i] == 0xFF);
    puts("water turn: reader rotations/directions; 48 ordinary, 16 periodic, and single-pass reentry navigation cases; interruption and resource fallback passed");
}
