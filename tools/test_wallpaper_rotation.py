#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""统一壁纸选择、递归轮播、触区、真实解码与配置恢复；只用临时TF。
Unified wallpaper picking, subtree rotation, hit zones, decoding and restore on private media.
"""
from pathlib import Path
import os,json,shutil,subprocess,tempfile,struct,zlib
R=Path(__file__).resolve().parents[1]
def png(w,h,pixels=None,color=0):
 def chunk(t,b):return struct.pack('>I',len(b))+t+b+struct.pack('>I',zlib.crc32(t+b))
 if pixels is None:pixels=[bytes([170])*w]*h
 return b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>IIBBBBB',w,h,8,color,0,0,0))+chunk(b'IDAT',zlib.compress(b''.join(b'\0'+row for row in pixels)))+chunk(b'IEND',b'')
with tempfile.TemporaryDirectory(prefix='wallpaper-',dir=R/'build') as tmp:
 base=Path(tmp);card=base/'card';card.mkdir()
 subprocess.run(['cc','-std=gnu11','-Wall','-Wextra','-Werror','-fsanitize=address,undefined','-Imain/ui',f'-DWALLPAPER_CARD_ROOT="{card}"','tools/wallpaper_rotation_host_test.c','main/ui/ui_wallpaper_rotation.c','-o',str(base/'policy')],cwd=R,check=True)
 subprocess.run([str(base/'policy')],cwd=R,check=True)
 shutil.rmtree(card);(card/'pictures/Albums/Child').mkdir(parents=True);(card/'pictures/Empty').mkdir();(card/'Other').mkdir()
 (base/'titles.txt').write_text('');(base/'build/simulator').mkdir(parents=True)
 (card/'pictures/a.png').write_bytes(png(342,608));(card/'pictures/b.png').write_bytes(png(684,1216))
 (card/'pictures/Albums/Child/c.png').write_bytes(png(342,608));(card/'pictures/Albums/wide.png').write_bytes(png(684,300));(card/'pictures/Empty/broken.png').write_text('broken')
 env={**os.environ,'PICO_SIM_CARD_ROOT':str(card)}
 def frame(view,events='',extra=None,book='/sdcard/books/none.txt'):
  p=subprocess.run([str(R/'build/simulator/render'),view,book,'0','48','build/simulator/frame.bin','titles.txt','0',','.join(['0']*30),'builtin',events],cwd=base,env={**env,**(extra or {})},capture_output=True,text=True,timeout=30)
  assert p.returncode==0,p.stderr[-2000:]
  return json.loads(p.stdout)
 def tap(x,y):return f't,{x},{y},{x},{y}'
 def item(state,path):
  index=state['wallpaper_items'].index(path);return tap(300,190+index*state['files_row_height']+state['files_row_height']//2)
 # 标题与空白不返回，按钮独立；上一级能浏览根目录，但根目录不能保存轮播。
 # Titles/whitespace never navigate; parent can reach the root, but root cannot be saved for rotation.
 s=frame('settings-30');assert s['wallpaper_directory']=='/sdcard/pictures' and s['settings_page']==30
 s=frame('settings-30',tap(350,83)+';'+tap(500,130));assert s['wallpaper_directory']=='/sdcard/pictures' and s['settings_page']==30
 s=frame('settings-30',tap(610,83));assert s['wallpaper_picker'][2]==1 and s['settings_page']==30 and s['files_view']==-1
 folders={i['path']:i['image_folder'] for i in s['files_items']}
 assert folders['/sdcard/pictures/Albums'] and not folders['/sdcard/pictures/Empty'],folders
 assert frame('settings-30',tap(58,83))['settings_page']==9
 s=frame('settings-29',tap(142,83)+';'+tap(342,1090));assert s['settings_page']==29 and s['wallpaper_directory']=='/sdcard' and not s['wallpaper_rotating']
 # 空/坏图目录不修改原选择，固定图片先预览再保存。
 # Empty/corrupt folders preserve settings; fixed images preview before save.
 s=frame('settings-29');empty=item(s,'/sdcard/pictures/Empty')
 s=frame('settings-29',empty+';'+tap(342,1090));assert s['settings_page']==29 and not s['wallpaper_rotating']
 s=frame('settings-30');choose=item(s,'/sdcard/pictures/a.png')
 s=frame('settings-30',choose);assert s['wallpaper_picker'][3:5]==[1,1] and s['settings_page']==30
 s=frame('settings-30',choose+';'+tap(342,1090));assert s['settings_page']==9 and s['wallpaper_path']=='/sdcard/pictures/a.png'
 assert frame('lock-wallpaper')['wallpaper_last']=='/sdcard/pictures/a.png'
 # Physical keys stay in the browser on single-page lists, unwind the preview
 # and nested folders individually, then return to Wallpaper from Pictures.
 back='k,1,0,0,0'
 assert frame('settings-30','k,0,0,0,0;k,2,0,0,0')['settings_page']==30
 assert frame('settings-30',back)['settings_page']==9
 s=frame('settings-30',choose+';'+back)
 assert s['settings_page']==30 and s['wallpaper_directory']=='/sdcard/pictures' and not s['wallpaper_picker'][3]
 s=frame('settings-30');album=item(s,'/sdcard/pictures/Albums')
 s=frame('settings-30',album+';'+back)
 assert s['settings_page']==30 and s['wallpaper_directory']=='/sdcard/pictures'
 # 本层只有宽图，子目录有合格竖图，应可启用且锁屏确实选择子目录图片。
 # A wide-only parent with a usable child image must enable rotation and select the child on lock.
 s=frame('settings-29');album=item(s,'/sdcard/pictures/Albums')
 s=frame('settings-29',album+';'+tap(342,1090));assert s['settings_page']==9 and s['wallpaper_path']=='/sdcard/pictures/Albums/' and s['wallpaper_rotating']
 assert frame('lock-wallpaper')['wallpaper_last']=='/sdcard/pictures/Albums/Child/c.png'
 (card/'pictures/Albums/Child/d.png').write_bytes(png(342,608))
 previous=''
 for _ in range(4):
  s=frame('lock-wallpaper');assert s['wallpaper_last']!=previous and '/Child/' in s['wallpaper_last'];previous=s['wallpaper_last']
 # 无卡/保存失败保留旧选择；设置备份恢复仍保留目录模式。
 # Failed saves preserve the old choice; settings backup/restore retains directory mode.
 frame('settings-11',tap(300,263));assert (card/'Pico-settings.backup').is_file()
 assert not frame('settings-30',tap(342,1090))['wallpaper_rotating']
 frame('settings-11',tap(300,567)+';'+tap(300,567));assert frame('settings-9')['wallpaper_path']=='/sdcard/pictures/Albums/'
 before=frame('settings-9')['wallpaper_path']
 for n in range(24):
  (card/'pictures'/f'page-{n:02}.png').write_bytes(png(8,8))
 for start in ('','t,610,83,610,83;'):
  s=frame('settings-30',start+'k,2,0,0,0')
  assert s['wallpaper_picker'][5]==1 and s['settings_page']==30
  assert frame('settings-30',start+'k,2,0,0,0;k,0,0,0,0')['wallpaper_picker'][5]==0
 slots={p.suffix:struct.unpack_from('<I',p.read_bytes(),8)[0] for p in (card/'.readpico/settings').glob('wallpaper.[ab]')}
 inactive='b' if slots.get('.a',0)>=slots.get('.b',0) else 'a'
 s=frame('settings-30',choose+';'+tap(342,1090),{'PICO_TEST_FOPEN_WRITE_FAIL':'/sdcard/.readpico/settings/wallpaper.'+inactive})
 assert s['settings_page']==30 and s['wallpaper_path']==before
 shutil.rmtree(card/'pictures/Albums')
 assert frame('lock-wallpaper')['wallpaper_path']==before
 # 宽、窄边界图各有两条裁切标记；预览和锁屏都必须裁掉标记。/ Both limit images carry edge markers that must disappear from preview and lock.
 wide_row=bytes([0])*39+bytes([85])*141+bytes([170])*141+bytes([255])*39
 narrow_rows=[bytes([0])*240]*22+[bytes([85])*240]*218+[bytes([170])*240]*218+[bytes([255])*240]*22
 (card/'pictures/wallpaper').mkdir()
 wall=card/'pictures/wallpaper'
 test_images=(
  ('wide',png(360,480,[wide_row]*480),361,[(168,490),(516,490)],[(8,608),(676,608)]),
  ('narrow',png(240,480,narrow_rows),239,[(342,176),(342,804)],[(342,8),(342,1208)]),
 )
 def tones(points):
  pixels=(base/'build/simulator/frame.bin').read_bytes()
  return [(pixels[y*342+x//2]>>(4*(x%2)))&15 for x,y in points]
 for name,data,outside_width,preview_points,lock_points in test_images:
  image=wall/f'{name}.png';image.write_bytes(data)
  outside=wall/'outside.png';outside.write_bytes(png(outside_width,480))
  s=frame('settings-30')
  invalid=item(s,'/sdcard/pictures/wallpaper/outside.png')
  assert frame('settings-30',invalid)['wallpaper_picker'][3:5]==[1,0]
  choose=item(s,f'/sdcard/pictures/wallpaper/{name}.png')
  s=frame('settings-30',choose)
  assert s['wallpaper_picker'][3:5]==[1,1]
  assert tones(preview_points)==[5,10]
  assert frame('settings-30',choose+';'+tap(342,1090))['wallpaper_path'].endswith(f'/{name}.png')
  assert frame('lock-wallpaper')['wallpaper_last'].endswith(f'/{name}.png')
  assert tones(lock_points)==[5,10]
  assert frame('settings-29',tap(342,1090))['wallpaper_rotating']
  assert frame('lock-wallpaper')['wallpaper_last'].endswith(f'/{name}.png')
  assert image.read_bytes()==data
  image.unlink();outside.unlink()
 # A transparent lock draws the actual reader body and leaves the regular wallpaper setting intact.
 covers=card/'pictures/reading covers';covers.mkdir()
 entry=tap(505,300)
 rotate_cover=tap(505,495)
 assert frame('settings-9',tap(179,300))['settings_page']==30
 assert frame('settings-9',tap(179,495))['settings_page']==29
 assert frame('settings-9',tap(342,300))['settings_page']==9
 assert frame('settings-9','t,179,300,505,300')['settings_page']==9
 empty=frame('settings-9',entry)
 assert empty['settings_page']==41 and empty['wallpaper_picker'][6]==0 and empty['wallpaper_picker'][8]==1048
 assert frame('settings-9',entry+';'+tap(626,1090))['wallpaper_picker'][5]==0
 row=bytes([0,0,0,0])*114+bytes([0,0,0,128])*114+bytes([0,0,0,255])*114
 cover=covers/'overlay.png';cover.write_bytes(png(342,608,[row]*608,color=6))
 (covers/'opaque.png').write_bytes(png(342,608))
 legacy=base/'build/simulator/nvs/read_pico/reader_cover'
 legacy.write_bytes(b'/sdcard/pictures/reading covers/overlay.png\0')
 assert frame('settings-9')['reading_cover_path'].endswith('/overlay.png')
 (card/'books').mkdir()
 book='/sdcard/books/reading.txt'
 (card/'books/reading.txt').write_text(('A quiet moment to read. '*25+'\n')*15)
 original=frame('settings-9')['wallpaper_path']
 state=frame('settings-9',entry)
 assert state['settings_page']==41 and state['wallpaper_directory']=='/sdcard/pictures/reading covers'
 opaque=item(state,'/sdcard/pictures/reading covers/opaque.png')
 assert frame('settings-9',entry+';'+opaque)['wallpaper_picker'][3:5]==[1,0]
 choose=item(state,'/sdcard/pictures/reading covers/overlay.png')
 assert frame('settings-9',entry+';'+choose)['wallpaper_picker'][3:5]==[1,1]
 state=frame('settings-9',entry+';'+choose+';'+tap(342,1090))
 assert state['settings_page']==9 and state['reading_cover_path'].endswith('/overlay.png')
 assert state['wallpaper_path']==original
 assert frame('settings-9',entry+';'+tap(58,83))['reading_cover_path']==state['reading_cover_path']
 kept=frame('settings-9',entry+';'+tap(342,1090))
 assert kept['settings_page']==41 and kept['reading_cover_path']==state['reading_cover_path']
 for n in range(18):
  (covers/f'page-{n:02}.png').write_bytes(png(8,8))
 for start in ('',tap(610,83)+';'):
  turn=entry+';'+start+tap(626,1090)
  assert frame('settings-9',turn)['wallpaper_picker'][5]==1
  assert frame('settings-9',turn+';'+tap(58,1090))['wallpaper_picker'][5]==0
 frame('lock-reading',book=book)
 assert tones([(75,30),(75,115),(75,1170),(330,30),(610,30)]) in ([15,15,15,7,0],[15,15,15,8,0])
 assert 10 in tones([(x,y) for y in range(190,570,2) for x in range(40,200)])
 (card/'markdown').mkdir()
 (card/'markdown/reading.md').write_text('# Reading\n\n'+('A quiet moment to read. '*25+'\n\n')*10)
 frame('lock-reading',book='/sdcard/markdown/reading.md')
 assert tones([(75,30),(610,30)])==[15,0]
 assert 10 in tones([(x,y) for y in range(190,650,2) for x in range(40,200)])
 orientation=base/'build/simulator/nvs/read_pico/book_screen'
 orientation.write_bytes(b'\x02')
 for reverse in ({},{'PICO_SIM_READER_REVERSE':'1'}):
  frame('lock-reading',extra=reverse,book=book)
  assert tones([(610,30),(610,1170)])==[0,0]
  assert 10 in tones([(x,y) for y in range(40,1170,3) for x in range(55,200)])
 orientation.unlink()
 cover.unlink()
 frame('lock-reading',book=book)
 fallback=(base/'build/simulator/frame.bin').read_bytes()
 frame('lock-wallpaper')
 assert (base/'build/simulator/frame.bin').read_bytes()==fallback
 off=frame('settings-9',entry+';'+tap(520,83))
 assert off['settings_page']==9 and not off['reading_cover_path']
 # Rotation accepts only transparent covers, stays in its own subtree, and survives a new process.
 album_dir=covers/'Album';album_dir.mkdir()
 turn=frame('settings-9',rotate_cover)
 assert turn['settings_page']==48 and turn['wallpaper_directory']=='/sdcard/pictures/reading covers'
 album=item(turn,'/sdcard/pictures/reading covers/Album')
 select=rotate_cover+';'+album+';'+tap(342,1090)
 assert frame('settings-9',select)['settings_page']==48
 (album_dir/'First.png').write_bytes(png(342,608,[row]*608,color=6))
 second=bytes([0,0,0,255])*114+bytes([0,0,0,128])*114+bytes([0,0,0,0])*114
 (album_dir/'Second.png').write_bytes(png(342,608,[second]*608,color=6))
 (album_dir/'Opaque.png').write_bytes(png(342,608))
 (album_dir/'Broken.png').write_bytes(b'broken')
 state=frame('settings-9',select)
 assert state['settings_page']==9 and state['reading_cover_path'].endswith('/Album/')
 assert state['wallpaper_path']==original
 observed=[]
 for _ in range(3):
  frame('lock-reading',book=book)
  observed.append(tones([(75,30),(610,30)]))
 assert set(map(tuple,observed))=={(15,0),(0,15)} and observed[0]==observed[2],observed
 frame('lock-wallpaper')
 assert (base/'build/simulator/frame.bin').read_bytes()==fallback
 assert frame('settings-9',rotate_cover+';'+tap(520,83))['reading_cover_path']==''
print('PASS unified fixed/rotation browser, precise header hit zones, thumbnails, preview/save, root rejection, child images, no repeats, backup and safe fallback')
print('PASS transparent cover selection, persistence, alpha blending, hidden reader chrome, missing image fallback and disable')
