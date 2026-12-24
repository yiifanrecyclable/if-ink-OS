#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""检查56px状态栏、新首页分区及紧靠状态栏的点击区域。/ Verify the 56px status band, home sections and newly raised hit targets."""
from pathlib import Path
import json,os,subprocess,tempfile
R=Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory(prefix='status56-',dir=R/'build') as tmp:
    base=Path(tmp);out=base/'build/simulator';out.mkdir(parents=True);card=base/'card'
    for n in ('books','markdown','fonts'):(card/n).mkdir(parents=True)
    (out/'titles.txt').write_text('');env={**os.environ,'PICO_SIM_CARD_ROOT':str(card)}
    def frame(view,events=''):
        p=subprocess.run([str(R/'build/simulator/render'),view,'','0','48','build/simulator/frame.bin','build/simulator/titles.txt','0',','.join(['0']*30),'builtin',events],cwd=base,env=env,capture_output=True,text=True,timeout=30)
        assert p.returncode==0,p.stderr
        return json.loads(p.stdout),(out/'frame.bin').read_bytes()
    def tone(data,x,y):return (data[y*342+x//2]>>(4 if x%2 else 0))&15
    meta,home=frame('baseline-home');g=meta['home_geometry']
    list_top,grid_top,col_center,col_step,row_step,week_y,record_top,recent_top = (g[i] for i in (0,3,4,5,6,8,9,10))
    assert (record_top,recent_top,list_top)==(376,696,712),g
    assert col_step==row_step==62,g
    week_top=week_y-17
    calendar_bottom=grid_top+3*row_step+44+7
    assert abs((week_top-record_top)-(recent_top-calendar_bottom))<=1,g
    assert grid_top-(week_y+17)==6,g
    def label_rows(x0,x1):
        return [y for y in range(week_top,grid_top) if any(tone(home,x,y)<8 for x in range(x0,x1))]
    for ink in (label_rows(128,185),label_rows(558,648)):
        assert ink and abs((ink[0]+ink[-1])/2-week_y)<=2,ink
    assert col_center-22==684-(col_center+6*col_step+22) and record_top<week_y<grid_top,g
    for y in (record_top,recent_top):assert all(tone(home,x,y)==6 for x in range(36,648)),y
    for lo,hi in ((record_top+2,grid_top),(recent_top+2,list_top+12)):
        assert all(tone(home,x,y)==15 for x in range(36,125) for y in range(lo,hi))
    assert any(tone(home,x,y)==0 for x in range(606,654) for y in range(19,42))
    assert all(tone(home,x,y)==15 for x in range(606,654) for y in range(44,56))
    for view in ('book-0','files-0','settings-9'):
        _,data=frame(view);assert data[:56*342]==home[:56*342],view
    meta,_=frame('book-0','t,240,70,240,70');assert meta['book_view']==8,meta['book_view']
    meta,_=frame('settings-9','t,50,65,50,65');assert meta['settings_page']==0,meta['settings_page']
    _,zh=frame('upgrade-splash')
    language=out/'nvs/read_pico/language'
    language.parent.mkdir(parents=True,exist_ok=True)
    language.write_bytes(b'\x01')
    _,en=frame('upgrade-splash')
    assert len(zh)==len(en)==684*1216//2
    assert zh[:750*342]==en[:750*342] and zh[750*342:]!=en[750*342:]
    assert set(zh[:250*342])=={255} and set(zh[850*342:])=={255}
    for lo,hi in ((282,434),(470,518),(525,568),(640,711),(784,830)):
        assert set(zh[lo*342:hi*342])!={255},(lo,hi)
    assert set(zh[651*342:698*342])!={255}
print('status layout: identical 56px status strips, 56/320/320/440/80 home geometry, battery raised and matching top hit targets passed')
