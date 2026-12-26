# SPDX-License-Identifier: Apache-2.0
"""Independent banner layers, outline compositing, draft transactions and v1 migration."""
from pathlib import Path
from datetime import date
import base64,json,os,shutil,struct,subprocess,tempfile,zlib
ROOT=Path(__file__).resolve().parents[1]
BANNER_TOP, BANNER_BOTTOM, GRID_TOP = 56, 376, 464
def tap(x,y):return f't,{x},{y},{x},{y}'
def png(width,height,tone):
    def chunk(kind,data):return struct.pack('!I',len(data))+kind+data+struct.pack('!I',zlib.crc32(kind+data)&0xffffffff)
    rows=(bytes(tone(x,y) for x in range(width)) if callable(tone) else bytes([tone])*width for y in range(height))
    pixels=b''.join(b'\0'+row for row in rows)
    return b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('!IIBBBBB',width,height,8,0,0,0,0))+chunk(b'IDAT',zlib.compress(pixels))+chunk(b'IEND',b'')
with tempfile.TemporaryDirectory(dir=ROOT/'build',prefix='banner-layers-') as temp:
    work=Path(temp);card=work/'card';out=work/'build/simulator';out.mkdir(parents=True)
    for folder in ('books','markdown/attachments','fonts','banner pic/sub'):(card/folder).mkdir(parents=True)
    shutil.copyfile(ROOT/'assets/fonts/PicoSans-Medium.ttf',card/'fonts/PicoSans-Medium.ttf')
    shutil.copyfile(ROOT/'assets/fonts/PicoSans-Medium.ttf',card/'fonts/Alternate.ttf')
    shutil.copyfile(ROOT/'assets/banner/default-banner.png',card/'banner pic/默认背景.png')
    (card/'banner pic/dark.png').write_bytes(png(684,300,0));(card/'banner pic/broken.png').write_bytes(b'invalid png')
    for i in range(7):
        (card/f'banner pic/background-{i}.png').write_bytes(png(68,30,32+i*16))
    (card/'banner pic/sub/not-listed.png').write_bytes(png(68,30,32))
    (out/'titles.txt').write_text('');env={**os.environ,'PICO_SIM_CARD_ROOT':str(card),'PICO_SIM_HOME_DAY':'20733'}
    def render(native='settings-21',events=''):
        p=subprocess.run([str(ROOT/'build/simulator/render'),native,'','0','48','build/simulator/frame.bin','build/simulator/titles.txt','0',','.join(['60']*30),'builtin',events,''],cwd=work,env=env,capture_output=True,text=True,timeout=30)
        assert p.returncode==0,p.stderr
        return json.loads(p.stdout),(out/'frame.bin').read_bytes()
    def banner(frame):
        # The editor alone overlays a localized slot label at the bottom right.
        return b''.join(frame[y*342:y*342+(272 if y>=320 else 342)]
                        for y in range(BANNER_TOP,BANNER_BOTTOM))
    def tone(frame,x,y):return (frame[y*342+x//2]>>(4 if x%2 else 0))&15
    config=out/'nvs/if_content/banner_v1'
    info,initial=render();assert info['banner_draft'][:5]==[1,0,66,1,1] and info['banner_draft'][11]==1
    home_info,home_frame=render('baseline-home')
    assert banner(initial)==banner(home_frame) and not config.exists()
    home_geometry=home_info['home_geometry']
    grid_top,row_step,recent_top=home_geometry[3],home_geometry[6],home_geometry[10]
    assert recent_top==BANNER_BOTTOM+320==696
    assert BANNER_BOTTOM<grid_top and grid_top+3*row_step+51<=recent_top
    def check_module_rules(frame):
        for y in (BANNER_BOTTOM,recent_top):
            assert frame[y*342:(y+2)*342] == bytes([0x66])*684
    check_module_rules(home_frame)
    assert tone(home_frame,342,BANNER_BOTTOM)<15 and tone(home_frame,342,recent_top)<15
    assert tone(initial,0,BANNER_BOTTOM)<15 and tone(initial,342,BANNER_BOTTOM)<15
    text_tab=tap(230,420)
    background_tab=tap(100,420)
    cancel=tap(532,417)
    save=tap(612,417)
    assert info['settings_page']==21 and info['banner_draft'][5]==0
    assert initial[330*342+315:376*342]!=home_frame[330*342+315:376*342]
    assert any(tone(initial,x,y)!=tone(home_frame,x,y) for x in range(570,637) for y in range(330,371))
    slot_b,other=render('settings-47')
    assert slot_b['banner_slot']==1 and banner(other)==banner(initial) and other!=initial
    assert render(events=text_tab+';'+tap(342,596))[0]['settings_page']==23
    assert render(events=text_tab+';'+tap(342,684))[0]['settings_page']==22
    # 核对局刷后、模拟器补画前的画面。/ Check the partial-refresh frame before the simulator repaints it.
    env['PICO_SIM_SETTINGS_LIVE_REFRESH']='1'
    edit=text_tab+';'+tap(342,596)
    clear=tap(464,462)
    switch_language=tap(65,1152)
    type_a=tap(42,975)
    enter=edit+';'+clear+';'+switch_language+';'+type_a
    for native,persisted in (('settings-21',config),('settings-47',out/'nvs/if_content/banner_b')):
        _,opened=render(native,edit)
        _,cleared=render(native,edit+';'+clear)
        info,typed=render(native,enter)
        assert info['settings_page']==23
        assert opened[210*342:410*342]!=cleared[210*342:410*342], (native,'clear did not repaint the field')
        assert cleared[210*342:410*342]!=typed[210*342:410*342], (native,'typing did not repaint the field')
        assert cleared[1104*342:1200*342]!=typed[1104*342:1200*342], (native,'keyboard mode did not repaint')
        info,_=render(native,enter+';'+tap(619,1152))
        assert info['settings_page']==21 and info['banner_text']=='a'
        info,_=render(native,enter+';'+tap(60,110))
        assert info['settings_page']==21 and info['banner_text']!='a' and not persisted.exists()
        info,_=render(native,enter+';'+tap(619,1152)+';'+save)
        assert info['quote_settings_committed'] and info['route']==0 and persisted.exists()
        assert render(native)[0]['banner_text']=='a'
        persisted.unlink()
    del env['PICO_SIM_SETTINGS_LIVE_REFRESH']
    off=text_tab+';'+tap(590,508)
    show=text_tab+';'+tap(480,508)
    info,image_only=render(events=off)
    assert info['banner_draft'][11]==0 and set(banner(image_only))!={255}
    assert render(events=off+';'+tap(342,596))[0]['settings_page']==21
    for i in range(4):
        info,_=render(events=text_tab+';'+tap(401+72*i,860))
        assert info['banner_draft'][3]==i and not config.exists()
    assert render(events=text_tab+';'+tap(615,772))[0]['quote_size']==68
    assert render(events=text_tab+';'+tap(471,772))[0]['quote_size']==64
    assert render(events=text_tab+';t,615,772,540,772')[0]['quote_size']==66
    font_entry=text_tab+';'+tap(342,684)
    fonts,_=render(events=font_entry)
    font_top,font_step=fonts['settings_geometry'][6:8]
    assert fonts['settings_page']==22
    info,_=render(events=font_entry+';'+tap(340,font_top+20))
    assert info['settings_page']==21 and info['banner_font'].endswith('Alternate.ttf') and not config.exists(), (info['settings_page'],info['banner_font'],info['settings_notice'],font_top,font_step)
    info,_=render(events=font_entry+';'+tap(340,font_top+20)+';'+tap(342,684)+';'+tap(340,font_top+font_step+20))
    assert info['settings_page']==21 and not info['banner_font']

    grid_state,grid=render()
    step=grid_state['banner_draft'][8]
    assert grid_state['banner_draft'][6:8]==[6,10] and grid_state['banner_items'][0]==''
    assert grid_state['banner_draft'][10]==6
    def tile(i):return 189+306*(i%2),GRID_TOP+step*(i//2)
    def choose_tile(i):
        x,y=tile(i)
        return tap(x,y+30)
    page_two='k,2,0,0,0'
    second,_=render(events=page_two)
    assert second['banner_draft'][6:8]==[4,10] and second['banner_draft'][9]==1
    assert render(events=tap(610,1088))[0]['banner_items']==second['banner_items']
    assert render(events=page_two+';k,0,0,0,0')[0]['banner_items']==grid_state['banner_items']
    assert all('/sub' not in path and not path.endswith('broken.png')
               for state in (grid_state,second) for path in state['banner_items'])
    def selection(name):
        for prefix,state in (('',grid_state),(page_two,second)):
            for index,path in enumerate(state['banner_items']):
                if path.endswith('/'+name):
                    event=choose_tile(index)
                    return (prefix+';' if prefix else '')+event, prefix, index
        raise AssertionError(name)
    choose,turn,dark=selection('dark.png')
    x,y=tile(dark)
    env['PICO_SIM_DEFER_BANNER_THUMBS']='1'
    _,placeholder=render(events=turn)
    del env['PICO_SIM_DEFER_BANNER_THUMBS']
    _,ready=render(events=turn)
    assert tone(ready,x,y+step//3)==0 and tone(placeholder,x,y+step//3)!=0
    info,all_on=render(events=choose)
    assert info['settings_page']==21 and info['banner_draft'][:2]==[1,0] and info['banner_draft'][11]==1
    assert sum(tone(all_on,xx,y+step//3)==0 and tone(ready,xx,y+step//3)==15
               for xx in range(x-145,x-65))>=3
    info,black=render(events=choose+';'+off)
    assert set(banner(black))=={0}
    assert min(tone(black,xx,yy) for yy in range(340,366) for xx in range(645,675))==0
    assert max(tone(black,xx,yy) for yy in range(340,366) for xx in range(645,675))>=13
    assert any(tone(all_on,x,y)==15 for y in range(BANNER_TOP,BANNER_BOTTOM) for x in range(36,624))
    base=render(events=choose+';'+text_tab)[0]['banner_draft'][12]
    assert render(events=choose+';'+text_tab+';'+tap(471,948))[0]['banner_draft'][12]==base-8
    assert render(events=choose+';'+text_tab+';'+tap(615,948))[0]['banner_draft'][12]==base+8
    assert render(events=choose+';'+text_tab+';'+tap(615,948)+';'+tap(543,948))[0]['banner_draft'][12]==base
    assert render(events=choose+';'+off+';'+show+';'+background_tab)[0]['banner_image'].endswith('/dark.png')
    assert render(events=choose+(';'+'k,0,0,0,0' if turn else '')+';'+choose_tile(0))[0]['banner_draft'][0]==0
    assert not config.exists()
    info,_=render(events=choose+';'+off+';'+cancel)
    assert info['route']==0 and not config.exists()
    assert render(events=choose+';t,612,417,520,417')[0]['route']==-1 and not config.exists()
    info,_=render(events=choose+';'+save)
    assert info['quote_settings_committed'] and info['route']==0
    assert config.exists() and banner(render('baseline-home')[1])==banner(all_on)
    saved=config.read_bytes()
    render(events=off+';'+cancel)
    assert config.read_bytes()==saved
    if os.getenv('BANNER_LAYER_TEST') == '1':
        # Fresh renderer processes model cache reuse across deep wake.
        caches = [card/'.readpico'/f'banner-{kind}-v1.bin' for kind in ('background','text')]
        def signatures():
            return [(p.stat().st_ino, p.stat().st_mtime_ns, p.read_bytes()) for p in caches]
        original = signatures()
        assert banner(render('baseline-home')[1]) == banner(all_on)
        assert signatures() == original

        fmt = '<IH6B192s160s288sH2x'
        values = list(struct.unpack(fmt, saved))
        values[1] = values[-1] = 70  # Exercise the quote height while ignoring the old date coordinate.
        config.write_bytes(struct.pack(fmt, *values))
        assert banner(render('baseline-home')[1]) == banner(render()[1])
        aligned = signatures()
        assert aligned[0] == original[0] and aligned[1] != original[1]
        env['PICO_SIM_HOME_DAY'] = '20734'
        assert banner(render('baseline-home')[1]) == banner(render()[1])
        assert signatures() == aligned
        env['PICO_SIM_HOME_DAY'] = '20733'

        damaged = bytearray(aligned[1][2]); damaged[-1] ^= 1
        caches[1].write_bytes(damaged)
        env['PICO_TEST_FSYNC_FAIL'] = '1'
        assert banner(render('baseline-home')[1]) == banner(render()[1])
        assert caches[1].read_bytes() == damaged and not list(caches[1].parent.glob('banner-*.tmp'))
        del env['PICO_TEST_FSYNC_FAIL']
        assert banner(render('baseline-home')[1]) == banner(render()[1])
        assert caches[1].read_bytes() == aligned[1][2]

        image_path = card/'banner pic/dark.png'
        image_original = image_path.read_bytes()
        replacement = png(684, 300, 32)
        size = max(len(image_original), len(replacement))
        # Leave dimensions, length and mtime unchanged across the replacement.
        image_path.write_bytes(image_original.ljust(size, b'\0'))
        first = banner(render('baseline-home')[1])
        stat = image_path.stat()
        before = signatures()
        image_path.write_bytes(replacement.ljust(size, b'\0'))
        os.utime(image_path, ns=(stat.st_atime_ns, stat.st_mtime_ns))
        second = banner(render('baseline-home')[1])
        assert first != second and second == banner(render()[1])
        after = signatures()
        assert after[0] != before[0] and after[1] == before[1]

        config.write_bytes(saved)
        print('PASS persistent Banner: exact overlap and date parity, cross-process reuse, CRC recovery, failed-write fallback, same-size/mtime replacement.')
    new_folder=card/'pictures/banner pic';new_folder.mkdir(parents=True)
    (new_folder/'new.png').write_bytes(png(684,300,187))
    assert banner(render('baseline-home')[1])==banner(all_on) and config.read_bytes()==saved
    moved_picker,_=render()
    assert moved_picker['banner_draft'][6:8]==[2,2]
    assert moved_picker['banner_items'][:2]==['','/sdcard/pictures/banner pic/new.png']
    chosen,_=render(events=choose_tile(1))
    assert chosen['settings_page']==21 and config.read_bytes()==saved
    (card/'banner pic/dark.png').unlink();info,missing=render('baseline-home');assert info['route']==-1 and banner(missing)!=banner(all_on) and tone(missing,50,160)==15
    # The quote can move across the full banner; actual ink remains within both bounds.
    current=list(struct.unpack('<IH6B192s160s288sH2x',saved));current[2]=0;current[3]=0
    for y in (0,296):
        current[-1]=y;config.write_bytes(struct.pack('<IH6B192s160s288sH2x',*current))
        info,frame=render();ys=[yy for yy in range(BANNER_TOP,BANNER_BOTTOM) if any(tone(frame,x,yy)<8 for x in range(36,648))]
        assert ys and min(ys)>=58 and max(ys)<BANNER_BOTTOM-2
        assert min(ys)<=62 if y==0 else max(ys)>=BANNER_BOTTOM-7
        before=info['banner_draft'][12]
        info,_=render(events=text_tab+';'+tap(615 if y==0 else 471,948));after=info['banner_draft'][12]
        assert after>before if y==0 else after<before
    # Explicit breaks are preserved in four actual lines at a fitting size, with exact Home/preview output.
    current=list(struct.unpack('<IH6B192s160s288sH2x',saved));current[2]=0;current[3]=0;current[4]=48;current[8]=b'one\ntwo\nthree\nfour';current[-1]=2
    config.write_bytes(struct.pack('<IH6B192s160s288sH2x',*current));info,four=render()
    assert info['banner_text']=='one\ntwo\nthree\nfour' and banner(four)==banner(render('baseline-home')[1])
    ys=[y for y in range(BANNER_TOP,BANNER_BOTTOM-2) if any(tone(four,x,y)<8 for x in range(36,648))];runs=[]
    for y in ys:
        if not runs or y>runs[-1][-1]+1:runs.append([y])
        else:runs[-1].append(y)
    assert len(runs)==4,runs
    # Legacy image-only/text-only snapshots retain old visibility and migrate without writes.
    old=list(struct.unpack('<IH6B192s160s288s',saved[:652]));old[0]=1;old[7]=0
    for mode in (0,1):
        old[2]=mode;old[3]=0;old[-1]=b'/sdcard/banner pic/\xe5\xb1\xb1\xe6\xb0\xb4\xe7\xa4\xba\xe4\xbe\x8b.png'
        blob=struct.pack('<IH6B192s160s288s',*old);config.write_bytes(blob)
        info,_=render();assert info['banner_draft'][11]==(not mode) and info['banner_draft'][1]==0 and config.read_bytes()==blob
    # The toolbar and final text row stay separate at every size in English.
    config.write_bytes(saved)
    language=out/'nvs/read_pico/language';language.parent.mkdir(parents=True,exist_ok=True);language.write_bytes(b'\x01')
    for index in range(4):
        render('settings-5',tap(108+156*index,300))
        info,frame=render(events=text_tab)
        assert info['system_language']==1 and info['banner_draft'][5]==1
        assert tone(frame,532,417)<8 and tone(frame,608,425)<8
        for x in (473,545,617):
            assert tone(frame,x,948+25)<15 and tone(frame,x-31,948+30)==15
    # 读取坏快照后保存按钮不能把临时默认值写回。/ Failed snapshot load must never save temporary defaults.
    config.write_bytes(b'broken snapshot')
    info,_=render(events=save)
    assert not info['quote_settings_committed'] and config.read_bytes()==b'broken snapshot'
    # Both slots can hold banners. Editing and saving B leaves every byte of A untouched.
    config.write_bytes(saved)
    render('settings-46',tap(340,244))
    home,both_banners=render('baseline-home')
    assert home['home_widgets']==[0,0]
    check_module_rules(both_banners)
    assert render('baseline-home','l,340,200,340,200')[0]['home_quote_slot']==0
    assert render('baseline-home','l,340,520,340,520')[0]['home_quote_slot']==1
    assert render('settings-21','k,1,0,0,0')[0]['route']==0
    assert render('settings-47',off+';'+cancel)[0]['route']==0
    assert not (out/'nvs/if_content/banner_b').exists()
    info,_=render('settings-47',choose_tile(1)+';'+save)
    assert info['quote_settings_committed'] and info['banner_slot']==1 and config.read_bytes()==saved
    assert (out/'nvs/if_content/banner_b').is_file()
    assert render('settings-47')[0]['banner_image'].endswith('/new.png')
    assert render('settings-21')[0]['banner_image'].endswith('/dark.png')

    # The aspect boundaries are inclusive. Black bands outside each centered crop disappear
    # in both the thumbnail and the actual preview.
    (new_folder/'tall.png').write_bytes(png(150,100,lambda x,y:170 if 12<=y<88 else 0))
    (new_folder/'wide.png').write_bytes(png(300,100,lambda x,y:170 if 36<=x<264 else 0))
    (new_folder/'taller.png').write_bytes(png(149,100,170))
    (new_folder/'wider.png').write_bytes(png(301,100,170))
    jpeg=base64.b64decode(
        '/9j/4AAQSkZJRgABAQAAAQABAAD/2wBDAAgGBgcGBQgHBwcJCQgKDBQNDAsLDBkSEw8UHRofHh0aHBwg'
        'JC4nICIsIxwcKDcpLDAxNDQ0Hyc5PTgyPC4zNDL/wAALCAAwAGABAREA/8QAFQABAQAAAAAAAAAAAAAA'
        'AAAAAAX/xAAUEAEAAAAAAAAAAAAAAAAAAAAA/9oACAEBAAA/AKAAAAAAAAAAAAAAAAAAAAAAAAP/2Q==')
    app_segment=b'\xff\xef'+struct.pack('!H',24002)+bytes(24000)
    (new_folder/'large-header.jpeg').write_bytes(jpeg[:2]+app_segment*3+jpeg[2:])
    gallery,frame=render()
    assert {Path(p).name for p in gallery['banner_items'] if p}=={'new.png','tall.png','wide.png','large-header.jpeg'}
    for name in ('wide.png','tall.png','large-header.jpeg'):
        i=next(i for i,p in enumerate(gallery['banner_items']) if p.endswith('/'+name))
        cx,top=tile(i)
        assert all(5<=tone(frame,xx,yy)<=13 for xx in (cx-70,cx,cx+70) for yy in (top+13,top+75))
        chosen,cropped=render(events=choose_tile(i)+';'+off)
        assert chosen['banner_image'].endswith('/'+name)
        assert all(5<=tone(cropped,x,y)<=13 for x in (12,342,605) for y in (66,216,360))
    for low,high in ((978,1010),(1010,1042)):
        assert any(tone(frame,x,y)<15 for y in range(low,high) for x in range(36,620))

    render('settings-45',tap(340,524))
    render('settings-46',tap(340,524))
    assert render('baseline-home')[0]['home_widgets']==[2,2]
    hold_calendar='l,340,520,340,520'
    render('baseline-home',hold_calendar+';'+tap(570,999))
    assert (out/'nvs/if_content/home_week_b').read_bytes()==b'\x01'
    assert not (out/'nvs/if_content/home_week_a').exists()
    # August spans six weeks with either first weekday. Only B's right grid changes.
    env['PICO_SIM_HOME_DAY']=str((date(2026,8,31)-date(1970,1,1)).days)
    _,with_lunar=render('baseline-home')
    check_module_rules(with_lunar)
    assert all(any(tone(with_lunar,x,y)<8 for x in range(205,638)
                   for y in range(57+376+row*40,57+376+(row+1)*40)) for row in range(6))
    week_sunday=tap(570,999)
    lunar_off=tap(570,1080)
    close_calendar=tap(628,930)
    _,without_lunar=render('baseline-home',hold_calendar+';'+week_sunday+';'+lunar_off+';'+close_calendar)
    assert (out/'nvs/if_content/home_lunar_b').read_bytes()==b'\x01'
    assert not (out/'nvs/if_content/home_lunar_a').exists()
    assert banner(with_lunar)==banner(without_lunar)
    assert all(with_lunar[y*342:y*342+96]==without_lunar[y*342:y*342+96] for y in range(376,696))
    lunar_line_x=range(268,322)
    lunar_line_y=range(376+57+40+28,376+57+40+36)
    assert any(tone(with_lunar,x,y)<15 for x in lunar_line_x for y in lunar_line_y)
    assert all(tone(without_lunar,x,y)==15 for x in lunar_line_x for y in lunar_line_y)
    assert render('baseline-home')[1]==without_lunar
    render('baseline-home',hold_calendar+';'+tap(420,1080))
    assert render('baseline-home')[1]==with_lunar
    render('baseline-home',hold_calendar+';r,410,1080,565,1080;a,565,999,410,999;'+close_calendar)
    assert (out/'nvs/if_content/home_lunar_b').read_bytes()==b'\x01'
    assert (out/'nvs/if_content/home_week_b').read_bytes()==b'\x00'
    print('PASS: Banner previews and return routes; calendar six-week layout and per-slot lunar visibility.')
