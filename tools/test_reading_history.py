#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Test real history storage and paged UI on an isolated TF card, without GUI automation."""
from pathlib import Path
from datetime import date,timedelta
import json,os,struct,subprocess,tempfile
R=Path(__file__).resolve().parents[1]
EPOCH=date(1970,1,1)
def day(d):return (d-EPOCH).days
with tempfile.TemporaryDirectory(prefix='history-',dir=R/'build') as tmp:
    base=Path(tmp);card=base/'card';card.mkdir();out=base/'build/simulator';out.mkdir(parents=True)
    env={**os.environ,'PICO_SIM_CARD_ROOT':str(card),'HISTORY_TEST_CARD':str(card)}
    binary=base/'storage-test'
    flags=['cc','-std=gnu11','-Wall','-Wextra','-Werror','-Wno-unused-parameter','-Wno-unused-function','-fsanitize=address,undefined','-fno-omit-frame-pointer','-ffunction-sections','-fdata-sections','-Dtime=history_test_time','-DPICO_SIM_CARD_PATH="unused"','-include','tools/simulator/fs.h']
    for inc in ('tools/simulator/include','main','main/app','main/book','main/font','main/ui','components/sc7a20h/include','components/read_pico_pmu/include','components/read_pico_transfer/include'):flags+=['-I'+inc]
    subprocess.run(flags+['tools/reading_history_host_test.c','main/book/reading_history_store.c','main/book/book_reading_stats.c','main/time_zone.c','main/book/record_store.c','tools/simulator/fs.c','tools/simulator/nvs.c','-Wl,-dead_strip','-o',str(binary)],cwd=R,check=True)
    subprocess.run([str(binary)],cwd=base,env=env,check=True)
    # Independent fixture with more than two years; daily rows cross month and year boundaries.
    store=card/'.readpico/reading'
    for p in store.glob('*.bin'):p.unlink()
    first=date(2024,2,28);today=date(2026,1,4);first_day=day(first);today_day=day(today)
    values={d:(0 if d%13==0 else (d%17+1)*65) for d in range(first_day,today_day+1)}
    values.update({today_day:5400,today_day-1:3600,today_day-2:10800,today_day-3:0})
    for d,seconds in values.items():
        if not seconds:continue
        actual=EPOCH+timedelta(days=d);path=store/f'{actual.year}.bin'
        fields=[0x49485231,d,seconds];checksum=2166136261
        for value in fields:
            for b in range(4):checksum=((checksum^((value>>(b*8))&255))*16777619)&0xffffffff
        with path.open('r+b' if path.exists() else 'w+b') as f:
            f.seek((actual-date(actual.year,1,1)).days*32);f.write(struct.pack('<4I',*fields,checksum))
    # Remove prior test NVS: migration has already been tested above.
    import shutil
    shutil.rmtree(out/'nvs',ignore_errors=True)
    shutil.rmtree(card/'.readpico/records',ignore_errors=True)
    (out/'titles.txt').write_text('')
    env['PICO_SIM_HOME_DAY']=str(today_day)
    seconds=[values.get(d,0) for d in range(today_day-29,today_day+1)]
    def frame(events='',scale=120):
        nvs=out/'nvs/read_pico';nvs.mkdir(parents=True,exist_ok=True);(nvs/'sys_size').write_bytes(bytes([scale]))
        result=subprocess.run([str(R/'build/simulator/render'),'baseline-home','','0','48','build/simulator/frame.bin','build/simulator/titles.txt','0',','.join(map(str,seconds)),'builtin',events],cwd=base,env=env,capture_output=True,text=True,timeout=30)
        assert result.returncode==0,result.stderr
        return json.loads(result.stdout)
    def assert_ticks(rendered):
        pixels=(out/'frame.bin').read_bytes()
        def tone(x,y):
            return (pixels[y*342+x//2]>>(4*(x%2)))&15
        target=rendered['reading_target']*60
        state=rendered['history_state']
        centers=[38+i*608//67 for i in range(68)]
        for row,elapsed in enumerate(rendered['history_seconds'][:state[4]]):
            filled=0
            if elapsed>=target:
                filled=68
            elif elapsed:
                filled=max(1,min(67,(elapsed*68+target//2)//target))
            top=state[10]+row*state[8]
            bands=[y for y in range(top,top+state[8]-12)
                   if all(tone(x,y)==(0 if i<filled else 6) for i,x in enumerate(centers))]
            assert len(bands)==20 and bands[-1]-bands[0]==19, (target,elapsed,bands)
            for i,x in enumerate(centers):
                for adjacent in (x-2,x+2):
                    assert tone(adjacent,bands[10])==(0 if i<filled else 15)
    opened='l,342,500,342,500'
    week_y=frame()['home_geometry'][8]
    more=f't,620,{week_y},620,{week_y}'
    assert frame(more)['history_state'][0]==1
    assert frame(f't,528,{week_y},528,{week_y}')['history_state'][0]==0
    assert frame()['reading_target']==90
    start=frame(opened);s=start['history_state'];assert s[0]==1 and s[1:3]==[0,0] and s[5:7]==[first_day,today_day],s
    rows=s[7];assert start['history_seconds'][:rows]==[values.get(today_day-i,0) for i in range(rows)]
    assert start['reading_target']==90
    assert_ticks(start)
    next_page=frame(opened+';k,2,0,0,0');assert next_page['history_state'][2]==1
    assert next_page['history_seconds'][0]==values[today_day-rows]
    assert frame(opened+';k,0,0,0,0')['history_state'][2]==0
    assert frame(opened+';k,1,0,0,0')['history_state'][0]==0
    assert frame(opened+';t,50,94,50,94')['history_state'][0]==0
    assert frame(opened+';t,50,94,115,94')['history_state'][0]==1
    assert frame(opened+';t,590,130,590,130')['history_state'][1]==0
    assert (out/'frame.bin').read_bytes()[127*342:129*342]==bytes([0x55])*684
    target_card=opened+';t,590,94,590,94'
    picker=frame(target_card)
    assert picker['history_state'][1]==1 and picker['history_state'][9]==90
    _,slider_top,_,slider_height=picker['history_target_slider']
    slider_y=slider_top+slider_height//2
    confirm=';t,554,890,554,890'
    cancel=';t,630,890,630,890'
    minus=';t,76,975,76,975'
    plus=';t,608,975,608,975'
    def slider_tap(minutes):
        x=52+round((minutes-30)*580/150)
        return f';t,{x},{slider_y},{x},{slider_y}'
    # All ten-minute steps persist across launches; list bars use the saved target.
    for minutes in range(30,181,10):
        selected=frame(target_card+slider_tap(minutes)+confirm)
        assert selected['history_state'][1]==0 and selected['reading_target']==minutes
        assert_ticks(selected)
        assert frame()['reading_target']==minutes
    assert frame(target_card+plus)['history_state'][9]==180
    assert frame(target_card+minus)['history_state'][9]==170
    assert frame(target_card+slider_tap(30)+minus)['history_state'][9]==30
    assert frame(target_card+slider_tap(30)+plus)['history_state'][9]==40
    drag=target_card+f';p,342,{slider_y},342,{slider_y};m,342,{slider_y},498,{slider_y}'
    dragged=frame(drag)
    assert dragged['history_state'][9]==150 and dragged['reading_target']==180
    assert frame(drag+f';r,342,{slider_y},682,{slider_y}')['history_state'][9]==180
    assert frame(drag+f';a,342,{slider_y},0,{slider_y}')['history_state'][9]==30
    assert frame(target_card+';t,50,94,50,94;t,260,1180,260,1180')['history_state'][:3]==[1,1,0]
    assert frame(target_card+minus+';t,630,890,560,890')['history_state'][:3]==[1,1,0]
    second=opened+';k,2,0,0,0;t,590,94,590,94'+minus
    assert frame(second+cancel)['history_state'][:3]==[1,0,1]
    assert frame(second+';k,1,0,0,0')['history_state'][:3]==[1,0,1]
    env['PICO_TEST_NVS_SET_FAIL']='home_goal_b'
    rejected=frame(second+confirm)
    del env['PICO_TEST_NVS_SET_FAIL']
    assert rejected['history_state'][:3]==[1,1,1] and rejected['history_state'][9]==170
    assert rejected['reading_target']==180
    assert frame()['reading_target']==180
    widget=(out/'nvs/if_content/home_mod_a')
    widget.write_bytes(b'\x01')
    frame('l,342,200,342,200;t,590,94,590,94'+minus+confirm)
    assert (out/'nvs/if_content/home_goal_a').read_bytes()==bytes([80])
    assert frame()['reading_target']==180
    widget.unlink()
    # Home's current-day cell and list bar both reach full/dark only at the same daily target.
    def gray_at(x,y):
        pixels=(out/'frame.bin').read_bytes();byte=pixels[y*342+x//2]
        return byte>>4 if x%2==0 else byte&15
    grid_top,first_col,col_step,row_step=frame()['home_geometry'][3:7]
    today_x=first_col+6*col_step
    today_y=grid_top+3*row_step+4
    assert gray_at(today_x,today_y)>3
    frame(target_card+slider_tap(90)+confirm)
    frame();assert gray_at(today_x,today_y)==3
    for scale in (100,120,140,160):
        rendered=frame(opened,scale)
        state=rendered['history_state'];assert state[4]<=state[7]<=10 and state[10]+state[7]*state[8]<=1048,state
        assert_ticks(rendered)
        assert frame(target_card,scale)['history_target_slider']==picker['history_target_slider']
    # Empty and unavailable cards have no invented historical totals; today's zero row remains usable.
    shutil.rmtree(store)
    seconds[:]=[0]*30
    empty=frame(opened);assert empty['history_state'][3:5]==[1,1] and not any(empty['history_seconds'])
    assert not list(store.glob('*.bin'))
print('reading history UI: daily totals, target persistence and saturation, year boundary, >2-year archive, paging, return, S/M/L/XL and empty data passed')
