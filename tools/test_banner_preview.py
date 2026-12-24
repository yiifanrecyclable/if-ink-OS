# SPDX-License-Identifier: Apache-2.0
"""Independent banner layers, outline compositing, draft transactions and v1 migration."""
from pathlib import Path
import json,os,shutil,struct,subprocess,tempfile,zlib
ROOT=Path(__file__).resolve().parents[1]
BANNER_TOP, BANNER_BOTTOM = 56, 376
def tap(x,y):return f't,{x},{y},{x},{y}'
def png(width,height,tone):
    def chunk(kind,data):return struct.pack('!I',len(data))+kind+data+struct.pack('!I',zlib.crc32(kind+data)&0xffffffff)
    pixels=b''.join(b'\0'+bytes([tone])*width for _ in range(height))
    return b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('!IIBBBBB',width,height,8,0,0,0,0))+chunk(b'IDAT',zlib.compress(pixels))+chunk(b'IEND',b'')
with tempfile.TemporaryDirectory(dir=ROOT/'build',prefix='banner-layers-') as temp:
    work=Path(temp);card=work/'card';out=work/'build/simulator';out.mkdir(parents=True)
    for folder in ('books','markdown/attachments','fonts','banner pic/sub'):(card/folder).mkdir(parents=True)
    shutil.copyfile(ROOT/'assets/fonts/PicoSans-Medium.ttf',card/'fonts/PicoSans-Medium.ttf')
    shutil.copyfile(ROOT/'assets/fonts/PicoSans-Medium.ttf',card/'fonts/Alternate.ttf')
    shutil.copyfile(ROOT/'assets/banner/default-banner.png',card/'banner pic/默认背景.png')
    (card/'banner pic/dark.png').write_bytes(png(684,300,0));(card/'banner pic/broken.png').write_bytes(b'invalid png')
    for i in range(8):
        (card/f'banner pic/sub/background-{i}.png').write_bytes(png(68,30,32+i*16))
    (out/'titles.txt').write_text('');env={**os.environ,'PICO_SIM_CARD_ROOT':str(card),'PICO_SIM_HOME_DAY':'20733'}
    def render(native='settings-21',events=''):
        p=subprocess.run([str(ROOT/'build/simulator/render'),native,'','0','48','build/simulator/frame.bin','build/simulator/titles.txt','0',','.join(['60']*30),'builtin',events,''],cwd=work,env=env,capture_output=True,text=True,timeout=30)
        assert p.returncode==0,p.stderr
        return json.loads(p.stdout),(out/'frame.bin').read_bytes()
    def banner(frame):return frame[BANNER_TOP*342:BANNER_BOTTOM*342]
    def tone(frame,x,y):return (frame[y*342+x//2]>>(4 if x%2 else 0))&15
    config=out/'nvs/if_content/banner_v1'
    info,initial=render();assert info['banner_draft'][:5]==[0,1,96,2,0] and info['banner_draft'][11]==1
    home_info,home_frame=render('baseline-home')
    assert banner(initial)==banner(home_frame) and not config.exists()
    home_geometry=home_info['home_geometry']
    grid_top,row_step,recent_top=home_geometry[3],home_geometry[6],home_geometry[10]
    assert recent_top==BANNER_BOTTOM+320==696
    assert BANNER_BOTTOM<grid_top and grid_top+3*row_step+51<=recent_top
    assert tone(home_frame,342,BANNER_BOTTOM)<15 and tone(home_frame,342,recent_top)<15
    assert tone(initial,0,BANNER_BOTTOM)==15 and tone(initial,342,BANNER_BOTTOM)<15
    # Three parent controls: background enters a secondary choice; text/date independently hide.
    assert render(events=tap(342,476))[0]['settings_page']==31
    assert render(events=tap(342,800))[0]['settings_page']==23
    assert render(events=tap(342,864))[0]['settings_page']==22
    off=tap(590,736);info,text_off=render(events=off);assert info['banner_draft'][11]==0
    assert render(events=off+';'+tap(342,800))[0]['settings_page']==21
    info,blank=render(events=off+';'+tap(590,568));assert info['banner_draft'][1]==0 and set(banner(blank))=={255}
    # All four alignments are live draft controls; the size slider lives in the font subpage.
    for i in range(4):
        info,_=render(events=tap(400+72*i,928));assert info['banner_draft'][3]==i and not config.exists()
    font_entry=tap(342,864)
    info,_=render(events=font_entry+';'+tap(612,300));assert info['quote_size']==120 and not config.exists()
    info,_=render(events=font_entry+';p,432,300,432,300;m,432,300,612,300;c,432,300,612,300');assert info['quote_size']==96 and not config.exists()
    info,_=render(events=font_entry+';'+tap(340,460));assert info['settings_page']==21 and info['banner_font'].endswith('Alternate.ttf') and not config.exists()
    info,_=render(events=font_entry+';'+tap(340,460)+';'+font_entry+';'+tap(340,550))
    assert info['settings_page']==21 and not info['banner_font'] and not config.exists()
    # Folder browsing, broken image rejection, exact home/preview parity and opaque black halo fixture.
    picker=tap(342,476)
    info,grid=render(events=picker);assert info['settings_page']==31
    paths=info['banner_items'];step=info['banner_draft'][8]
    assert info['banner_draft'][10]==6
    def tile(i):return 189+306*(i%2),366+step*(i//2)
    def choose_tile(i):
        x,y=tile(i)
        return tap(x,y+20)
    index=next(i for i,p in enumerate(paths) if p.endswith('/sub'))
    enter_sub=picker+';'+choose_tile(index)
    sub,_=render(events=enter_sub);assert sub['settings_page']==31 and sub['banner_draft'][6:8]==[6,8]
    second,_=render(events=enter_sub+';k,2,0,0,0');assert second['banner_draft'][6:8]==[2,8] and second['banner_draft'][9]==1
    back,_=render(events=enter_sub+';k,2,0,0,0;k,0,0,0,0');assert back['banner_items']==sub['banner_items']
    parent,_=render(events=enter_sub+';'+tap(600,316));assert parent['banner_items']==paths
    assert render(events=picker+';'+tap(600,316))[0]['settings_page']==31
    broken=next(i for i,p in enumerate(paths) if p.endswith('/broken.png'))
    assert render(events=picker+';'+choose_tile(broken))[0]['settings_page']==31 and not config.exists()
    dark=next(i for i,p in enumerate(paths) if p.endswith('/dark.png'))
    x,y=tile(dark)
    env['PICO_SIM_DEFER_BANNER_THUMBS']='1'
    _,placeholder=render(events=picker)
    del env['PICO_SIM_DEFER_BANNER_THUMBS']
    assert tone(grid,x,y+step//3)==0 and tone(placeholder,x,y+step//3)!=0
    choose=picker+';'+choose_tile(dark)
    info,all_on=render(events=choose);assert len(set(all_on[BANNER_BOTTOM*342:(BANNER_BOTTOM+2)*342]))==1 and all_on[BANNER_BOTTOM*342]!=255;assert info['banner_draft'][:2]==[1,1] and info['banner_draft'][11]==1
    _,selected=render(events=choose+';'+picker)
    assert tone(selected,x-147,y+step//3)==0 and tone(grid,x-147,y+step//3)==15
    info,date_only=render(events=choose+';'+off);assert info['banner_draft'][11]==0
    info,text_only=render(events=choose+';'+tap(590,568));assert info['banner_draft'][1]==0
    for frame in (all_on,date_only,text_only):assert any(tone(frame,x,y)==15 for y in range(BANNER_TOP,BANNER_BOTTOM) for x in range(36,648))
    none=choose+';'+off+';'+tap(590,568);info,black=render(events=none);assert set(banner(black))=={0}
    # Short height sliders support absolute taps, dragging, and cancellation without writes.
    base=render(events=choose)[0]['banner_draft'][5]
    assert render(events=choose+';'+tap(648,640))[0]['banner_draft'][5]==260
    assert render(events=choose+';'+tap(216,640))[0]['banner_draft'][5]==4
    drag=';p,400,640,400,640;m,400,640,560,640'
    assert render(events=choose+drag)[0]['banner_draft'][5]==base
    assert render(events=choose+drag+';c,400,640,560,640')[0]['banner_draft'][5]==base
    info,_=render(events=choose+drag+';r,400,640,560,640')
    assert info['banner_draft'][5]==212 and info['banner_draft'][12]==render(events=choose)[0]['banner_draft'][12]
    assert render(events=choose+';'+tap(200,640))[0]['banner_draft'][5]==base
    assert render(events=choose+';'+off+';'+tap(648,1016))[0]['banner_draft'][12]==render(events=choose)[0]['banner_draft'][12]
    # Releasing a captured slider over Save must not accidentally persist the draft.
    render(events=choose+';p,400,640,400,640;m,400,640,500,1098;t,400,640,500,1098')
    assert not config.exists()
    assert render(events=choose+';'+tap(342,476)+';'+tap(342,240))[0]['banner_draft'][0]==0
    assert not config.exists()
    # Cancel leaves storage untouched; final Save alone commits the complete layered state.
    render(events=none+';'+tap(180,1098));assert not config.exists()
    info,_=render(events=choose+';'+tap(500,1098));assert info['quote_settings_committed'] and info['route']==0
    assert config.exists() and banner(render('baseline-home')[1])==banner(all_on)
    saved=config.read_bytes();render(events=off+';'+tap(180,1098));assert config.read_bytes()==saved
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
        values[1] = values[-1] = 70  # Date and quote overlap deliberately.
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
    moved_picker,_=render(events=picker)
    assert [path for path in moved_picker['banner_items'] if path]==['/sdcard/banner pic','/sdcard/pictures/banner pic/new.png']
    legacy_picker,_=render(events=picker+';'+choose_tile(0))
    assert '/sdcard/banner pic/dark.png' in legacy_picker['banner_items']
    chosen,_=render(events=picker+';'+choose_tile(1))
    assert chosen['settings_page']==21 and config.read_bytes()==saved
    (card/'banner pic/dark.png').unlink();info,missing=render('baseline-home');assert info['route']==-1 and banner(missing)==banner(initial)
    # The quote can move across the full banner; actual ink remains within both bounds.
    current=list(struct.unpack('<IH6B192s160s288sH2x',saved));current[2]=0;current[3]=0
    for y in (0,296):
        current[-1]=y;config.write_bytes(struct.pack('<IH6B192s160s288sH2x',*current))
        info,frame=render();ys=[yy for yy in range(BANNER_TOP,BANNER_BOTTOM) if any(tone(frame,x,yy)<8 for x in range(36,648))]
        assert ys and min(ys)>=58 and max(ys)<BANNER_BOTTOM-2
        assert min(ys)<=62 if y==0 else max(ys)>=BANNER_BOTTOM-7
        before=info['banner_draft'][12]
        info,_=render(events=tap(648 if y==0 else 216,1016));after=info['banner_draft'][12]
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
        info,_=render();assert info['banner_draft'][11]==(not mode) and info['banner_draft'][1]==(not mode) and config.read_bytes()==blob
    # Both localized footer capsules share the same width at every system text size.
    language=out/'nvs/read_pico/language';language.parent.mkdir(parents=True,exist_ok=True);language.write_bytes(b'\x01')
    for index in range(4):
        render('settings-5',tap(108+156*index,300))
        info,frame=render();assert info['system_language']==1
        left=[x for x in range(60,342) if tone(frame,x,1098)<8]
        right=[x for x in range(342,624) if tone(frame,x,1098)<8]
        assert left and right and max(left)-min(left)==max(right)-min(right)
        assert max(left)<min(right)-16
    # 读取坏快照后保存按钮不能把临时默认值写回。/ Failed snapshot load must never save temporary defaults.
    config.write_bytes(b'broken snapshot')
    info,_=render(events=tap(480,1098))
    assert not info.get('quote_committed',False) and config.read_bytes()==b'broken snapshot'
    print('PASS: Banner thumbnail grid, placeholders, selection outline, paging, folders, layered preview, Save/Cancel, missing-image fallback and v1 migration.')
