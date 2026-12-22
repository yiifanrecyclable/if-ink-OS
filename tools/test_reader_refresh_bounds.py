#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exercise the production high-level crop, column mask and committed display history."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / "components/epdiy/src/highlevel.c").read_text()
functions = source[source.index("static enum EpdDrawError hl_update_area("):
                   source.index("void epd_hl_set_all_white(")]
harness = r'''
#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
typedef struct {int x,y,width,height;} EpdRect;
typedef struct {
    uint8_t *front_fb,*back_fb,*difference_fb,*dirty_columns;
    bool *dirty_lines;
    const void *waveform;
} EpdiyHighlevelState;
enum EpdDrawMode { MODE_DU, MODE_PACKING_1PPB_DIFFERENCE=16 };
enum EpdDrawError { EPD_DRAW_SUCCESS, EPD_DRAW_INVALID_CROP, SCAN_FAILED };
enum { W=32, H=48 };
static int scans, expected_first, expected_stop, expected_top, expected_bottom;
static bool portrait, fail;
static int epd_width(void){return W;}
static int epd_height(void){return H;}
static int epd_rotated_display_width(void){return portrait?H:W;}
static int epd_rotated_display_height(void){return portrait?W:H;}
static EpdRect epd_full_screen(void){return(EpdRect){0,0,W,H};}
static EpdRect _inverse_rotated_area(int x,int y,int w,int h){
    return portrait?(EpdRect){y,H-x-w,h,w}:(EpdRect){x,y,w,h};
}
static uint32_t esp_timer_get_time(void){return 0;}
static void hl_record_timing(int a,int b,int c){(void)a;(void)b;(void)c;}
static void epd_leading_skip_discard(void){}
#define TRACE_HL_TIMING(a,b,c) ((void)0)
#define ESP_LOGI(...) ((void)0)
static const char *TAG="test";
static void epd_difference_column_range(EpdRect a,int *first,int *end){
    assert(a.x>=0&&a.x+a.width<=W);*first=0;*end=W;
}
static EpdRect epd_difference_image_cropped(const uint8_t *front,const uint8_t *back,EpdRect area,
                                           uint8_t *diff,bool *lines,uint8_t *columns){
    (void)diff;memset(lines,0,H*sizeof(*lines));memset(columns,0,W/2);
    EpdRect dirty={0};
    for(int y=area.y;y<area.y+area.height;++y)for(int x=0;x<W;++x){
        int at=y*(W/2)+x/2, mask=0x0f<<(4*(x&1));
        if((front[at]^back[at])&mask){
            lines[y]=true;columns[x/2]|=mask;
            if(x>=area.x&&x<area.x+area.width)dirty.width=dirty.height=1;
        }
    }
    return dirty;
}
static enum EpdDrawError epd_draw_base(EpdRect a,const uint8_t *diff,EpdRect crop,int mode,
                                      int temp,const bool *lines,const uint8_t *columns,const void *waveform){
    (void)a;(void)diff;(void)crop;(void)mode;(void)temp;(void)waveform;
    ++scans;
    for(int x=0;x<W;++x)assert(!!(columns[x/2]&(0x0f<<(4*(x&1))))==(x>=expected_first&&x<expected_stop));
    for(int y=0;y<H;++y)assert(lines[y]==(y>=expected_top&&y<expected_bottom));
    return fail?SCAN_FAILED:EPD_DRAW_SUCCESS;
}
'''
checks = r'''
int main(void){
    (void)TAG;
    uint8_t front[W*H/2],back[W*H/2],diff[W*H],columns[W/2];
    bool lines[H];
    EpdiyHighlevelState hl={front,back,diff,columns,lines,0};
    for(int rotated=0;rotated<2;++rotated)for(int full=0;full<2;++full)for(int failed=0;failed<2;++failed){
        portrait=rotated;fail=failed;
        memset(front,0x88,sizeof(front));memset(back,0xff,sizeof(back));
        const EpdRect rect={5,7,11,13};
        const EpdRect native=_inverse_rotated_area(rect.x,rect.y,rect.width,rect.height);
        expected_first=native.x;expected_stop=native.x+native.width;
        expected_top=native.y;expected_bottom=native.y+native.height;
        assert(epd_hl_update_area_exact(&hl,MODE_DU,25,rect,full)==(fail?SCAN_FAILED:EPD_DRAW_SUCCESS));
        for(int y=0;y<H;++y)for(int x=0;x<W;++x){
            const bool drawn=!fail&&x>=expected_first&&x<expected_stop&&y>=expected_top&&y<expected_bottom;
            assert(((back[y*(W/2)+x/2]>>(4*(x&1)))&0x0f)==(drawn?8:15));
        }
    }
    memset(front,0xff,sizeof(front));memset(back,0xff,sizeof(back));front[0]=0;
    portrait=false;fail=false;
    assert(epd_hl_update_area_exact(&hl,MODE_DU,25,(EpdRect){5,0,3,1},false)==EPD_DRAW_SUCCESS);
    assert(scans==8&&back[0]==0xff);
    assert(epd_hl_update_area_exact(&hl,MODE_DU,25,(EpdRect){31,0,3,1},false)==EPD_DRAW_INVALID_CROP);
    return 0;
}
'''
with tempfile.TemporaryDirectory(prefix="reader-refresh-",dir=root/"build") as tmp:
    test=Path(tmp)/"crop.c"
    test.write_text(harness+functions+checks)
    app=test.with_suffix("")
    subprocess.run(["cc","-std=c11","-Wall","-Wextra","-Werror","-fsanitize=address,undefined",
                    str(test),"-o",str(app)],check=True)
    subprocess.run([str(app)],check=True)
print("Reader refresh passed: pixel-exact rotated crop, odd edges, unchanged crop, and failed scan history.")
