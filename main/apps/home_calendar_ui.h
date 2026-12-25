/* SPDX-License-Identifier: Apache-2.0
 * 中文：首页农历月历与每个位置独立的显示设置。
 * English: Home lunar month view with independent display settings for each slot.
 */
static void calendar_label(uint8_t *fb,int x,int y,int px,const char *text,int fg,int bg) {
    ui_text_fixed_vc_gray(fb,x,y,px,text,EPD_DRAW_ALIGN_CENTER,fg,bg);
}

static void draw_home_calendar(uint8_t *fb,int top,bool sunday,bool show_lunar) {
    time_t now=(time_t)((uint64_t)s_reading_end_day*86400);
    struct tm today;
    if(!s_reading_days_valid || !gmtime_r(&now,&today)) {
        ui_text_vc(fb,342,top+160,UI_TEXT_BODY,UI_MSG("请先设置日期与时间"),EPD_DRAW_ALIGN_CENTER,false);
        return;
    }
    static const char *const weekday[]={UI_MSG("星期日"),UI_MSG("星期一"),UI_MSG("星期二"),UI_MSG("星期三"),
        UI_MSG("星期四"),UI_MSG("星期五"),UI_MSG("星期六")};
    static const char *const short_zh[]={"日","一","二","三","四","五","六"};
    static const char *const short_en[]={"Sun","Mon","Tue","Wed","Thu","Fri","Sat"};
    static const char *const month_en[]={"Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec"};
    const int year=today.tm_year+1900, month=today.tm_mon;
    int32_t first=(int32_t)s_reading_end_day-today.tm_mday+1;
    int offset=(first+4-(sunday?0:1))%7;
    static const int month_days[]={31,28,31,30,31,30,31,31,30,31,30,31};
    int length=month_days[month]+(month==1&&year%4==0&&(year%100!=0||year%400==0));
    const int weeks=(offset+length+6)/7, row_height=240/weeks;
    char label[40];
    bool en=ui_i18n_english();
    if(en)ui_snprintf(label,sizeof(label),"%s %d",month_en[month],year);
    else ui_snprintf(label,sizeof(label),"%d 年 %d 月",year,month+1);
    calendar_label(fb,105,top+50,26,label,4,15);
    ui_snprintf(label,sizeof(label),"%d",today.tm_mday);
    calendar_label(fb,105,top+138,135,label,0,15);
    calendar_label(fb,105,top+209,30,weekday[today.tm_wday],0,15);
    if(ui_lunar_short_label((int32_t)s_reading_end_day,true,label,sizeof(label)))
        calendar_label(fb,105,top+252,28,label,4,15);
    epd_fill_rect((EpdRect){193,top+30,1,261},0xcc,fb);
    epd_fill_rect((EpdRect){205,top+50,433,1},0xbb,fb);
    for(int col=0;col<7;++col){
        int x=232+63*col;
        int name=(col+(sunday?0:1))%7;
        calendar_label(fb,x,top+31,24,en?short_en[name]:short_zh[name],4,15);
        for(int row=0;row<weeks;++row){
            int day=row*7+col-offset+1;
            int y=top+57+row*row_height;
            bool in_month=day>=1&&day<=length;
            bool selected=day==today.tm_mday;
            int32_t stamp=first+day-1;
            int shown=day;
            if(!in_month) {
                time_t date=(time_t)((int64_t)stamp*86400);
                struct tm adjacent;
                if(!gmtime_r(&date,&adjacent))continue;
                shown=adjacent.tm_mday;
            }
            if(selected)ui_fill_round_rect(fb,(EpdRect){x-25,y,51,row_height-4},7,0x11);
            ui_snprintf(label,sizeof(label),"%d",shown);
            const int number_y=show_lunar?(in_month?row_height/4:row_height/3):(row_height-4)/2;
            const int number_px=show_lunar?(weeks==6?24:26):32;
            calendar_label(fb,x,y+number_y,number_px,label,
                           selected?15:in_month?0:10,selected?1:15);
            if(show_lunar&&in_month&&ui_lunar_short_label(stamp,false,label,sizeof(label)))
                calendar_label(fb,x,y+(2*row_height)/3,weeks==6?16:18,label,selected?14:5,selected?1:15);
        }
    }
}

static int s_calendar_editor=-1;

static ui_action_card_t home_calendar_card(void) {
    const int top=UI_NAV_TOP-250;
    return (ui_action_card_t){.top=top,.close={592,top+4,76,76}};
}

static EpdRect calendar_switch_rect(bool lunar) {
    return (EpdRect){348,UI_NAV_TOP-(lunar?88:169),300,64};
}

static void draw_calendar_switch(uint8_t *fb,bool lunar,const char *name,
                                 const char *left,const char *right,bool select_right) {
    EpdRect track=calendar_switch_rect(lunar);
    const int center_y=track.y+track.height/2, half=track.width/2;
    ui_text_vc(fb,36,center_y,UI_TEXT_BODY,name,EPD_DRAW_ALIGN_LEFT,false);
    ui_fill_round_rect(fb,track,track.height/2,0xd0);
    ui_draw_round_rect(fb,track,track.height/2,0x90);
    const char *labels[]={left,right};
    int px=ui_text_fit_px(UI_TEXT_BODY,left,half-20,track.height-10);
    int right_px=ui_text_fit_px(UI_TEXT_BODY,right,half-20,track.height-10);
    if(right_px<px)px=right_px;
    for(int i=0;i<2;++i){
        int x=track.x+i*half;
        bool active=(i==1)==select_right;
        if(active){
            EpdRect knob=ui_inset_rect((EpdRect){x,track.y,half,track.height},4);
            ui_fill_round_rect(fb,knob,knob.height/2,UI_NAV_ACTIVE_GRAY);
        }
        ui_text_fixed_vc_gray(fb,x+half/2,center_y,px,labels[i],EPD_DRAW_ALIGN_CENTER,
                              active?15:0,active?(UI_NAV_ACTIVE_GRAY>>4):13);
    }
}

static void draw_home_calendar_editor(uint8_t *fb) {
    ui_action_card_t card=home_calendar_card();
    ui_nav_draw_action_card(fb,card);
    ui_nav_close_in(fb,card.close);
    ui_text_vc(fb,36,card.top+42,UI_TEXT_TITLE,UI_MSG("日历"),EPD_DRAW_ALIGN_LEFT,false);
    draw_calendar_switch(fb,false,UI_MSG("每周起始日"),UI_MSG("星期一"),UI_MSG("星期日"),
                         s_home_calendar_sunday[s_calendar_editor]);
    ui_hairline(fb,UI_NAV_TOP-96,36,612,UI_GRAY_ITEM_LINE);
    draw_calendar_switch(fb,true,UI_MSG("显示农历"),UI_MSG("开启"),UI_MSG("关闭"),
                         !s_home_calendar_show_lunar[s_calendar_editor]);
}

static app_redraw_t home_calendar_gesture(const ui_gesture_event_t *ev) {
    bool tap=ev->type==UI_GESTURE_TAP;
    if(!tap&&ev->type!=UI_GESTURE_SWIPE_L&&ev->type!=UI_GESTURE_SWIPE_R)return APP_REDRAW_NONE;
    ui_action_card_t card=home_calendar_card();
    if(tap&&ui_rect_hit(card.close,ev->x0,ev->y0)&&ui_rect_hit(card.close,ev->x,ev->y)){
        s_calendar_editor=-1;return APP_REDRAW_PAGE;
    }
    for(int i=0;i<2;++i) {
        bool lunar=i==1;
        EpdRect track=calendar_switch_rect(lunar);
        if(!ui_rect_hit(track,ev->x0,ev->y0)||!ui_rect_hit(track,ev->x,ev->y))continue;
        bool right=tap?ev->x>=track.x+track.width/2:ev->type==UI_GESTURE_SWIPE_R;
        bool value=lunar?!right:right;
        bool *selected=lunar?&s_home_calendar_show_lunar[s_calendar_editor]:&s_home_calendar_sunday[s_calendar_editor];
        if(*selected==value)return APP_REDRAW_NONE;
        esp_err_t result=lunar?content_home_calendar_set_show_lunar((unsigned)s_calendar_editor,value):
                               content_home_calendar_set_sunday((unsigned)s_calendar_editor,value);
        if(result!=ESP_OK)
            ui_nav_notice_show(UI_MSG("保存失败，请重试"),esp_timer_get_time()/1000);
        else
            *selected=value;
        return APP_REDRAW_PAGE;
    }
    return APP_REDRAW_NONE;
}
