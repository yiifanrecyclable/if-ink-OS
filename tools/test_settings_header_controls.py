#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exercise real Settings header exits and inert title/blank areas on isolated media."""
from pathlib import Path
import json,os,subprocess,tempfile

ROOT=Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory(prefix='settings-header-',dir=ROOT/'build') as tmp:
    work=Path(tmp);card=work/'card';(card/'pictures').mkdir(parents=True)
    (work/'build/simulator').mkdir(parents=True);(work/'titles.txt').write_text('')
    (card/'books').mkdir()
    (card/'books/Title.txt').write_text('Title fixture\nA paragraph of text.\n')
    nvs=work/'build/simulator/nvs/read_pico';nvs.mkdir(parents=True)
    env={**os.environ,'PICO_SIM_CARD_ROOT':str(card)}
    def frame(view,events='',mode=0,path='/sdcard/books/none.txt'):
        args=[str(ROOT/'build/simulator/render'),view,path,str(mode),'48',
              'build/simulator/frame.bin','titles.txt','0','0','builtin',events]
        p=subprocess.run(args,cwd=work,env=env,capture_output=True,text=True,timeout=30)
        assert p.returncode==0,p.stderr[-1500:]
        return json.loads(p.stdout)
    tap=lambda x,y:f't,{x},{y},{x},{y}'
    pages=(1,2,3,5,9,11,12,13,14,20,22,24,26,27,28,35,39)
    destinations={3:2,12:27,22:21,26:14,28:27,39:27}
    for page in pages:
        view=f'settings-{page}'
        for x,y in ((342,83),(115,83),(30,30),(580,135)):
            state=frame(view,tap(x,y))
            assert state['settings_page']==page,(page,x,y,state['settings_page'])
        state=frame(view,tap(58,83))
        assert state['settings_page']==destinations.get(page,0),(page,state['settings_page'])
        state=frame(view,'t,58,83,115,83')
        assert state['settings_page']==page,(page,'release outside exit',state['settings_page'])
        state=frame(view,'k,1,0,0,0')
        assert state['settings_page']==destinations.get(page,0),(page,state['settings_page'])
        for key in (0,2):
            state=frame(view,f'k,{key},0,0,0')
            assert state['settings_page']==page and state['route']==-1,(page,key,state['route'])
    for retired in (31,32):
        state=frame(f'settings-{retired}')
        assert state['settings_page']==21 and state['banner_draft'][5]==0
    assert frame('settings-0','k,1,0,0,0')['route']==0
    assert frame('settings-19','k,1,0,0,0')['settings_page']==0
    for x,y in ((342,83),(115,83),(30,30)):
        state=frame('settings-19',tap(x,y))
        assert state['settings_page']==19,state['settings_page']
    for x,y in ((342,83),(115,83),(30,30)):
        state=frame('transfer-2',tap(x,y),3)
        assert state['route']<0 and state['transfer_view']==2,state
    assert frame('transfer-2',tap(58,83),3)['route']==3
    env['PICO_SIM_SAVED_WIFI']='1'
    open_forget=tap(562,315)
    raw=work/'build/simulator/frame.bin'
    state=frame('transfer-2',open_forget,3)
    assert state['transfer_view']==2 and state['route']==-1
    assert state['transfer_saved_wifi'] and state['transfer_forget_open']
    top=state['transfer_forget_card_top']
    pixels=raw.read_bytes()
    assert 800<top<1000 and pixels[top*342:(top+1)*342]==bytes([0x55])*342
    assert pixels[127*342]>0x55  # The original header is still visible through the faded backdrop.
    for event in (tap(502,1080),tap(630,top+50),tap(58,90),'k,1,0,0,0',tap(170,1138)):
        dismissed=frame('transfer-2',open_forget+';'+event,3)
        assert dismissed['transfer_view']==2 and dismissed['route']==-1
        assert dismissed['transfer_saved_wifi'] and not dismissed['transfer_forget_open'],event
    dragged=frame('transfer-2',open_forget+';t,180,1080,500,1080',3)
    assert dragged['transfer_saved_wifi'] and dragged['transfer_forget_open']
    confirmed=frame('transfer-2',open_forget+';'+tap(180,1080),3)
    assert not confirmed['transfer_saved_wifi'] and not confirmed['transfer_forget_open']
    assert confirmed['transfer_view']==2 and confirmed['route']==-1
    del env['PICO_SIM_SAVED_WIFI']
    for event in (tap(120,90),tap(58,40),tap(58,130),'t,58,90,115,90'):
        state=frame('cloud-0',event,path='titles.txt')
        assert state['route']==-1 and state['cloud_command']==0,state
    for event in (tap(58,90),'k,1,0,0,0'):
        state=frame('cloud-0',event,path='titles.txt')
        assert (state['route'],state['cloud_command'])==(2,4),state
    for view,mode in (('transfer-0',0),('transfer-1',0),('transfer-1',1),('transfer-1',2),('transfer-2',3),('transfer-3',3)):
        def outcome(state):
            return state['route'],state['transfer_view'],state['transfer_mode']
        before=outcome(frame(view,mode=mode))
        for event in (tap(115,90),tap(58,40),tap(58,130),'t,58,90,115,90'):
            assert outcome(frame(view,event,mode))==before,(view,mode,event)
        by_key=outcome(frame(view,'k,1,0,0,0',mode))
        assert by_key!=before and outcome(frame(view,tap(58,90),mode))==by_key,(view,mode,by_key,before)
    frame('transfer-1',mode=1)
    def qr_pixels():
        data=raw.read_bytes()
        return b''.join(data[y*342+111:y*342+231] for y in range(306,546))
    current_qr=qr_pixels()
    assert any(b!=255 for b in current_qr)
    env['PICO_SIM_TRANSFER_QR_ON_UPLOAD_END']='1'
    frame('transfer-1',mode=1)
    assert qr_pixels()==current_qr, 'QR was stale when the address changed as an upload ended'
    del env['PICO_SIM_TRANSFER_QR_ON_UPLOAD_END']
    # 检查最大字号下的实际墨迹与阅读页同款通长线。/ Check real glyph ink and the same edge-to-edge rule at XL.
    (nvs/'sys_size').write_bytes(b'\xa0')
    assert not frame('book-1',path='/sdcard/books/Title.txt')['reader_fullscreen']
    reader=raw.read_bytes()
    def icon(data):
        return b''.join(data[y*342+12:y*342+46] for y in range(56,124))
    for language in (0,1):
        (nvs/'language').write_bytes(bytes([language]))
        for view,mode in [('cloud-0',0),('transfer-0',0),('transfer-2',3),('transfer-3',3)]+[
            (f'settings-{page}',0) for page in pages]+[('settings-19',0)]:
            state=frame(view,mode=mode,path='titles.txt')
            assert state['system_size']==160
            data=raw.read_bytes()
            assert icon(data)==icon(reader),(view,language)
            assert data[127*342:129*342]==reader[127*342:129*342]==bytes([0x55])*684,(view,language)
            assert all(data[y*342+50:y*342+292]==b'\xff'*242 for y in range(117,127)),(view,language)
            if view=='settings-2':
                assert all(data[y*342+18:y*342+324]==bytes([0x55])*306 for y in (600,601))
    (nvs/'sys_size').unlink()
    (nvs/'language').unlink()
    # The retired manual-log page is no longer exposed; the last device row still opens BOOT.
    assert frame('settings-33')['settings_page']==0
    assert frame('settings-25')['settings_page']==2
    geometry=frame('settings-0')['settings_geometry']
    top, tab_y, pager_y, rows, step = geometry[:5]
    choose_device= tap(505,tab_y)
    choose_personal= tap(170,tab_y)
    root=lambda events='': frame('settings-0',events)
    assert root()['settings_geometry'][14:]==[0,0]
    assert root(choose_device)['settings_geometry'][14:]==[1,0]
    assert root(choose_device+';'+choose_personal)['settings_geometry'][14:]==[0,0]
    for event in ('u,300,900,300,420','d,300,420,300,900',tap(64,pager_y),
                  'k,0,0,0,0',f't,170,{tab_y},505,{tab_y}'):
        assert root(choose_device+';'+event)['settings_geometry'][14:]==[1,0],event
    if rows < 9:
        assert root(choose_device+';'+tap(620,pager_y))['settings_geometry'][14:]==[1,1]
        assert root(choose_device+';k,2,0,0,0')['settings_geometry'][14:]==[1,1]
    for index,page in ((0,2),(1,35),(2,34),(4,14),(5,24),(6,27),(7,11),(8,13)):
        page_index,row=divmod(index,rows)
        y=top+step*row+step//2
        interaction=choose_device+(';' + tap(620,pager_y))*page_index+';'+tap(340,y)
        assert root(interaction)['settings_page']==page,(index,page)
        returned=root(interaction+';k,1,0,0,0')
        assert returned['settings_page']==0 and returned['settings_geometry'][14:]==[1,page_index]
    wifi_page,wifi_row=divmod(6,rows)
    wifi_prefix=(tap(620,pager_y)+';')*wifi_page
    wifi_y=top+step*wifi_row+step//2
    wifi=root(wifi_prefix+tap(340,wifi_y))
    assert wifi['route']==5
    assert root(wifi_prefix+f't,340,{wifi_y},670,{wifi_y}')['route']==-1
    root()
    personal=raw.read_bytes()
    root(choose_device)
    device=raw.read_bytes()
    right_labels = [b"".join(device[y*342+250:y*342+314]
                             for y in range(top+i*step+step//4,top+i*step+3*step//4))
                    for i in (0,1,2)]
    assert right_labels[0] == right_labels[1] == right_labels[2]
    assert any(byte != 0xff for byte in right_labels[2])
    assert personal[56*342:129*342]==device[56*342:129*342]
    assert personal[127*342:129*342]==reader[127*342:129*342]
    assert personal[1136*342:]==device[1136*342:]
    for x in (189,495):
        y=225
        assert (personal[y*342+x//2]!=0xff)==(x==189)
        assert (device[y*342+x//2]!=0xff)==(x==495)
    # 用生产刷新回调核对分组下划线、列表及翻页器，再点击可见首行。
    # Check the visible group underline, list and pager through the production redraw callback, then tap the first row.
    next_page=tap(620,pager_y)
    if rows < 9:
        root(choose_device+';'+next_page)
        device_next=raw.read_bytes()
    env['PICO_SIM_SETTINGS_LIVE_REFRESH']='1'
    first_row=tap(340,top+step//2)
    assert root(choose_device+';'+first_row)['settings_page']==2
    assert root(choose_device)['settings_geometry'][14:]==[1,0]
    body=slice(129*342,1136*342)
    assert raw.read_bytes()[body]==device[body], 'device tab switched without repainting the list'
    if rows < 9:
        assert root(choose_device+';'+next_page)['settings_geometry'][14:]==[1,1]
        assert raw.read_bytes()[body]==device_next[body]
        assert root(choose_device+';'+next_page+';'+tap(64,pager_y))['settings_geometry'][14:]==[1,0]
        assert raw.read_bytes()[body]==device[body]
    assert root(choose_device+';'+choose_personal)['settings_geometry'][14:]==[0,0]
    assert raw.read_bytes()[body]==personal[body]
    assert root(choose_device+';'+choose_personal+';'+first_row)['settings_page']==5
    del env['PICO_SIM_SETTINGS_LIVE_REFRESH']
    refresh=choose_device+';'+tap(340,top+3*step+step//2)
    assert root(refresh)['settings_page']==0
    assert (nvs/'home_full').read_bytes()==b'\x01'
    assert root(refresh)['settings_geometry'][14:]==[1,0]
    assert (nvs/'home_full').read_bytes()==b'\x00'
    for size in (100,160):
        (nvs/'sys_size').write_bytes(bytes([size]))
        (nvs/'language').write_bytes(b'\x01')
        assert root()['system_language']==1
        english=raw.read_bytes()
        for left,right in ((55,320),(364,630)):
            def has_ink(y):
                line=english[y*342+left//2:y*342+right//2]
                return any((px&15)<8 or (px>>4)<8 for px in line)
            assert any(has_ink(y) for y in range(158,184))
            assert any(has_ink(y) for y in range(194,219))
            assert not any(has_ink(y) for y in range(220,225))


print('PASS Settings header exits: bounded press/release, inert titles/blanks, nested destinations, input and WiFi return')
