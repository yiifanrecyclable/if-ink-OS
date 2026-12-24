#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""验证完整封面比例、独立缓存、7px圆角与网格位置；不操作用户卡。/ Verify aspect-preserved covers, separate caches, 7px corners and grid positions on a private card."""
from pathlib import Path
import json,os,struct,subprocess,tempfile,zipfile,zlib,io
R=Path(__file__).resolve().parents[1]
def png(w,h,value=64,white_bottom=False):
    def chunk(t,d):return struct.pack('!I',len(d))+t+d+struct.pack('!I',zlib.crc32(t+d)&0xffffffff)
    pixels=b''.join(b'\0'+bytes([255 if white_bottom and y>=3*h//4 else value])*w for y in range(h))
    return b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('!IIBBBBB',w,h,8,0,0,0,0))+chunk(b'IDAT',zlib.compress(pixels))+chunk(b'IEND',b'')
with tempfile.TemporaryDirectory(prefix='shelf-fit-',dir=R/'build') as tmp:
    base=Path(tmp);card=base/'card';out=base/'build/simulator';out.mkdir(parents=True)
    for n in ('books','markdown','fonts'):(card/n).mkdir(parents=True)
    sizes={'A-tall.epub':(320,480),'B-square.epub':(400,400),'C-wide.epub':(600,300)}
    for name,(w,h) in sizes.items():
        with zipfile.ZipFile(card/'books'/name,'w') as z:
            z.writestr('mimetype','application/epub+zip')
            z.writestr('META-INF/container.xml','<container xmlns="urn:oasis:names:tc:opendocument:xmlns:container"><rootfiles><rootfile full-path="OPS/content.opf"/></rootfiles></container>')
            z.writestr('OPS/content.opf','<package xmlns="http://www.idpf.org/2007/opf" version="2.0"><metadata xmlns:dc="http://purl.org/dc/elements/1.1/"><dc:title>'+name+'</dc:title><meta name="cover" content="cover"/></metadata><manifest><item id="cover" href="cover.png" media-type="image/png"/><item id="chapter" href="chapter.xhtml" media-type="application/xhtml+xml"/></manifest><spine><itemref idref="chapter"/></spine></package>')
            z.writestr('OPS/cover.png',png(w,h,white_bottom=name=='B-square.epub'));z.writestr('OPS/chapter.xhtml','<html><body><p>Reading test.</p></body></html>')
    (card/'books/D-coverless.txt').write_text('Coverless book.');sizes['D-coverless.txt']=(176,240)
    (out/'titles.txt').write_text('');env={**os.environ,'PICO_SIM_CARD_ROOT':str(card)}
    def frame(view='book-0',path=''):
        p=subprocess.run([str(Path(os.environ.get('PICO_SIM_RENDER', R/'build/simulator/render')).resolve()),view,path,'0','48','build/simulator/frame.bin','build/simulator/titles.txt','0',','.join(['0']*30),'builtin',''],cwd=base,env=env,capture_output=True,text=True,timeout=30)
        assert p.returncode==0,p.stderr
        return json.loads(p.stdout),(out/'frame.bin').read_bytes()
    def tone(data,x,y):return (data[y*342+x//2]>>(4 if x%2 else 0))&15
    def assert_corner_outline(data,x,y,width,height):
        radius=7
        for left,top in ((True,True),(False,True),(True,False),(False,False)):
            def corner_tone(dx,dy):
                sx=x+dx if left else x+width-1-dx
                sy=y+dy if top else y+height-1-dy
                return tone(data,sx,sy)
            black=set()
            for dy in range(radius+1):
                for dx in range(radius+1):
                    shade=corner_tone(dx,dy)
                    if (radius-dx)**2+(radius-dy)**2>radius**2:
                        assert shade==15,(x,y,left,top,dx,dy,shade)
                    if shade==0:
                        black.add((dx,dy))
            # An unbroken black path must join both straight edges without relying on diagonal contact.
            pending=[(radius,0)]
            while pending:
                point=pending.pop()
                if point not in black:
                    continue
                if point==(0,radius):
                    break
                black.remove(point)
                dx,dy=point
                pending.extend(((dx+1,dy),(dx-1,dy),(dx,dy+1),(dx,dy-1)))
            else:
                raise AssertionError(("disconnected cover outline",x,y,left,top))

    state,data=frame();geometries=state['shelf_geometry'];assert geometries[0][1]==148
    assert geometries[0][0]==12 and geometries[2][0]+geometries[2][2]==672,geometries[:3]
    centers={};tracks=[]
    for name,g in zip(state['book_items'],geometries):
        source_w,source_h=sizes[Path(name).name];x,y,w,h=g[4:8]
        assert abs(w*source_h-h*source_w)<=max(source_w,source_h),(name,g)
        assert g[8:10]==[w,h] and w<=200 and h<=216 and w<=g[2]-12,(name,g)
        assert_corner_outline(data,x,y,w,h)
        assert tone(data,x+10,y+10)<15,(name,g)
        if Path(name).name=='B-square.epub':
            assert {tone(data,x+w//2+dx,y+7*h//8+dy) for dx in range(4) for dy in range(4)}=={15}
        centers.setdefault(g[1],set()).add(y+h//2)
        tracks.append(g[10:14])
        assert g[10]==g[0]+(g[2]-g[12])//2 and g[12]<g[2]-12 and g[13]==4,g
        assert tone(data,g[10],g[11])<15 and tone(data,g[10]+g[12]-1,g[11])<15,g
    assert all(len(c)==1 for c in centers.values()),geometries[:4]
    assert len({t[2] for t in tracks})==1,tracks
    assert tracks[0][2]==geometries[0][7]*176//240,tracks
    assert geometries[0][7]>geometries[1][7]>geometries[2][7]
    assert tracks[0][1]==geometries[0][1]+geometries[0][7]+8
    cache=card/'.readpico/covers'
    # 每次渲染模拟冷启动；命中后磁盘文件保持原样。/ Each renderer starts cold; verified hits leave the files unchanged.
    persistent=list(cache.glob('*-200x216-fit.bin'));assert len(persistent)==4
    stable={p.name:p.read_bytes() for p in persistent}
    unchanged_stat={p.name:(p.stat().st_ino,p.stat().st_mtime_ns) for p in persistent}
    frame()
    assert stable=={p.name:p.read_bytes() for p in persistent}
    assert unchanged_stat=={p.name:(p.stat().st_ino,p.stat().st_mtime_ns) for p in persistent} # A fresh-process hit does not rewrite persistent artwork.
    # 首页复用四宫格封面，覆盖三种比例及无封面书。/ Home reuses the large shelf cover across three aspect ratios and coverless books.
    for name,(source_w,source_h) in sizes.items():
        frame('book-1','/sdcard/books/'+name)
        home,pixels=frame('baseline-home');x,y,w,h,sw,sh=home['home_cover_geometry']
        assert sw>0 and sh>0,(name,home['home_cover_geometry'])
        assert abs(w*source_h-h*source_w)<=max(source_w,source_h),(name,w,h)
        assert 28<=x and x+w<=216 and 0<h<=246,(name,x,y,w,h)
        ink_rows=[row for row in range(698,1136) if any(tone(pixels,col,row)<15 for col in range(28,216))]
        assert ink_rows[0]==y and ink_rows[-1]>=y+h+24,(name,ink_rows[0],ink_rows[-1],y,h)
        assert abs((ink_rows[0]-696)-(1136-ink_rows[-1]-1))<=2,(name,ink_rows[0],ink_rows[-1])
        assert_corner_outline(pixels,x,y,w,h)
        assert tone(pixels,x+w//2,y+h//2)<15
    assert len(list(cache.glob('*-284x300-fit.bin')))==4
    assert all(p.name.endswith(('-200x216-fit.bin','-284x300-fit.bin')) for p in cache.glob('*.bin'))
    assert stable=={p.name:p.read_bytes() for p in persistent}
    # 同一网格的两档字号复用同一图像尺寸。/ Both text sizes within a grid share its cover dimensions.
    nvs=out/'nvs/read_pico';nvs.mkdir(parents=True,exist_ok=True)
    small_sizes=None
    for scale in (100,120):
        (nvs/'sys_size').write_bytes(bytes([scale]))
        small,_=frame()
        resized={path:g[6:10] for path,g in zip(small['book_items'],small['shelf_geometry'])}
        if small_sizes is not None:
            assert resized==small_sizes,(scale,resized,small_sizes)
        small_sizes=resized
        assert all(g[6:8]==g[8:10] for g in small['shelf_geometry'][:4])
    # 大字模式仍使用两列并限制封面不超出单元格。/ Large type retains two columns and bounded covers.
    for scale in (140,160):
        (nvs/'sys_size').write_bytes(bytes([scale]))
        large,pixels=frame();grid=large['shelf_geometry']
        assert grid[0][0]==40 and grid[4]==[0]*14
        for g in grid[:4]:
            x,y,w,h=g[4:8]
            assert g[8:10]==[w,h] and w<=284 and h<=300,g
            assert x>=g[0] and x+w<=g[0]+g[2]
            assert_corner_outline(pixels,x,y,w,h)
            assert g[12]==300*176//240,g
            # 整行封面/进度/两行标题均向下留白，末尾仍有空间。/ Each large-cover block is inset below the row top and leaves room at the bottom.
            assert y>g[1] and g[11]+4<g[1]+g[3],g
        assert grid[0][5]+grid[0][7]//2==grid[1][5]+grid[1][7]//2
        assert grid[2][5]+grid[2][7]//2==grid[3][5]+grid[3][7]//2
        assert grid[0][12]==grid[1][12]==grid[2][12]==grid[3][12]

    # Use an explicit name sort so the test cover remains in the three exported first entries after reading four books.
    preferences=out/'nvs/if_content';preferences.mkdir(parents=True,exist_ok=True)
    (preferences/'books').write_bytes(bytes([4]))
    # Real ZIP/EPUB/PNG path: same-size and same-mtime image replacement must retire old pixels.
    source=card/'books/A-tall.epub';original=source.read_bytes();st=source.stat()
    image=next(png(320,480,value) for value in range(128,255) if len(png(320,480,value))==len(png(320,480)))
    bio=io.BytesIO()
    with zipfile.ZipFile(io.BytesIO(original)) as src,zipfile.ZipFile(bio,'w') as dst:
        for info in src.infolist():dst.writestr(info,image if info.filename=='OPS/cover.png' else src.read(info.filename))
    assert len(bio.getvalue())==len(original)
    baseline,pixels=frame();index=baseline['book_items'].index('/sdcard/books/A-tall.epub');g=baseline['shelf_geometry'][index]
    old_tone=tone(pixels,g[4]+g[6]//2,g[5]+g[7]//2)
    source.write_bytes(bio.getvalue());os.utime(source,ns=(st.st_atime_ns,st.st_mtime_ns))
    updated,pixels=frame();g=updated['shelf_geometry'][index]
    assert tone(pixels,g[4]+g[6]//2,g[5]+g[7]//2)>old_tone
    assert source.stat().st_size==st.st_size and source.stat().st_mtime_ns==st.st_mtime_ns
    # Corrupt the real persistent payload and confirm deterministic regeneration.
    disk=next(p for p in cache.glob('*-284x300-fit.bin') if p.read_bytes()[56:344].split(b'\0')[0]==b'/sdcard/books/A-tall.epub')
    correct=disk.read_bytes();disk.write_bytes(correct[:-1]+bytes([correct[-1]^255]))
    frame();assert disk.read_bytes()==correct
    disk_state=(disk.stat().st_ino,disk.stat().st_mtime_ns);frame();assert disk_state==(disk.stat().st_ino,disk.stat().st_mtime_ns)

print('shelf covers: portrait/square/landscape aspect ratios, bounded cached pixels, verified cross-session reuse and source replacement/corruption recovery, vertically centered covers, uniform caption/progress columns, continuous 7px outlines, shared full-aspect Home covers and 3x3/2x2 geometry passed')
