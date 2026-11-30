#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""SD wallpaper persistence under failed NVS and torn writes; real Settings/file/web/lock flows.
中文：内部NVS不可写和TF半写下的壁纸持久化，真实设置/文件/网页/锁屏路径。
"""
from pathlib import Path
import subprocess,tempfile,os,json,shutil,struct,zlib,hashlib
from PIL import Image
R=Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory(prefix='wallpaper-prefs-',dir=R/'build') as tmp:
 work=Path(tmp);card=work/'card';out=work/'build/simulator';out.mkdir(parents=True)
 for name in ('pictures','Photos','books','fonts','markdown'):(card/name).mkdir(parents=True)
 for file,tone in (('A.png',85),('B.png',170)):Image.new('L',(684,1216),tone).save(card/'pictures'/file)
 (out/'titles.txt').touch();ns=out/'nvs/read_pico';ns.mkdir(parents=True);(ns/'wallpaper').write_bytes(b'/sdcard/pictures/A.png\0')
 originals={f:hashlib.sha256(f.read_bytes()).digest() for f in card.rglob('*.png')}
 def frame(view,events='',fault=False,mounted=True):
  env={**os.environ,'PICO_SIM_CARD_ROOT':str(card if mounted else work/'absent-card'),'PICO_TEST_NVS_COMMIT_FAIL':'always'}
  if fault:env['PICO_TEST_WALLPAPER_WRITE_FAIL']='1'
  p=subprocess.run([str(R/'build/simulator/render'),view,'','0','48','build/simulator/frame.bin','build/simulator/titles.txt','0','0','builtin',events],cwd=work,env=env,capture_output=True,text=True,timeout=30)
  assert p.returncode==0,p.stderr[-1200:]
  return json.loads(p.stdout),(out/'frame.bin').read_bytes()
 _,fallback=frame('lock-default',mounted=False)
 assert frame('lock-wallpaper',mounted=False)[1]==fallback
 assert fallback[:570*342]==b'\xff'*(570*342) and fallback[648*342:]==b'\xff'*((1216-648)*342)
 assert 0 in fallback[572*342:602*342] and 0 in fallback[618*342:644*342]
 assert set(fallback)<={0x00,0x0f,0xf0,0xff}
 assert frame('settings-9')[0]['wallpaper_path']=='/sdcard/pictures/A.png' # Legacy NVS remains readable.
 listing=frame('settings-30')[0]
 def select(path):
  index=listing['wallpaper_items'].index(path);step=listing['files_row_height'];y=190+step*index+step//2
  return f't,180,{y},180,{y};t,342,1090,342,1090'
 # Preview then confirm through the current unified file picker.
 events=select('/sdcard/pictures/B.png')
 s,_=frame('settings-30',events);assert s['wallpaper_path']=='/sdcard/pictures/B.png' and s['settings_page']==9,s
 assert frame('settings-9')[0]['wallpaper_path']=='/sdcard/pictures/B.png'
 frame('lock-wallpaper');b=(out/'frame.bin').read_bytes();assert sum(b)//len(b)>120
 # The original NVS selection was never touched; TF has priority after a fresh process.
 assert (ns/'wallpaper').read_bytes()==b'/sdcard/pictures/A.png\0'
 # A torn inactive write cannot remove the last complete choice, and failure remains visible in preview.
 failed,_=frame('settings-30',select('/sdcard/pictures/A.png'),fault=True)
 assert failed['wallpaper_path']=='/sdcard/pictures/B.png' and failed['settings_page']==30 and failed['wallpaper_picker'][3:5]==[1,1],failed
 assert failed['files_notice']=='保存失败，请重试',failed['files_notice']
 assert frame('settings-9')[0]['wallpaper_path']=='/sdcard/pictures/B.png'
 # Default/reset also commits explicitly on TF, overriding a nonempty legacy NVS key.
 assert frame('settings-30','t,342,1090,342,1090')[0]['wallpaper_path']==''
 assert frame('settings-9')[0]['wallpaper_path']==''
 assert frame('lock-wallpaper')[1]==fallback
 assert all(hashlib.sha256(f.read_bytes()).digest()==v for f,v in originals.items())
 # A card with the new folders opens the wallpaper subfolder. Legacy implicit defaults still win.
 (card/'pictures/wallpaper').mkdir()
 default=card/'pictures/wallpaper/默认壁纸.png'
 legacy_default=card/'pictures/默认壁纸.png'
 Image.new('L',(684,1216),204).save(default)
 assert '/sdcard/pictures/wallpaper/默认壁纸.png' in frame('settings-30')[0]['wallpaper_items']
 _,fresh_frame=frame('lock-wallpaper');assert fresh_frame[200*342+100]==0xcc
 Image.new('L',(684,1216),51).save(legacy_default)
 _,old_frame=frame('lock-wallpaper');assert old_frame[200*342+100]==0x33
 for broken in (default,legacy_default):broken.write_bytes(b'corrupt PNG')
 assert frame('lock-wallpaper')[1]==fallback
 assert frame('settings-9')[0]['wallpaper_path']==''
 # Probe the fixed-record backend under ASan/UBSan, independently of the large renderer.
 test=work/'unit.c';test.write_text(r'''
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "wallpaper_preferences.h"
int main(void){wallpaper_preferences_t value={0},out={0};
 snprintf(value.path,sizeof(value.path),"%s/A.png",WALLPAPER_CARD_ROOT);assert(wallpaper_preferences_save(&value)==ESP_OK);assert(wallpaper_preferences_load(&out)==ESP_OK&&!strcmp(value.path,out.path));
 snprintf(value.path,sizeof(value.path),"%s/B.png",WALLPAPER_CARD_ROOT);assert(wallpaper_preferences_save(&value)==ESP_OK);
 char slot[512];snprintf(slot,sizeof(slot),"%s/.readpico/settings/wallpaper.b",WALLPAPER_CARD_ROOT);FILE *f=fopen(slot,"r+b");assert(f);fputc(0,f);fclose(f);assert(wallpaper_preferences_load(&out)==ESP_OK&&strstr(out.path,"/A.png"));
 assert(wallpaper_preferences_save(&value)==ESP_OK);setenv("PICO_TEST_WALLPAPER_WRITE_FAIL","1",1);snprintf(value.path,sizeof(value.path),"%s/C.png",WALLPAPER_CARD_ROOT);assert(wallpaper_preferences_save(&value)!=ESP_OK);assert(wallpaper_preferences_load(&out)==ESP_OK&&strstr(out.path,"/B.png"));
 puts("PASS: wallpaper CRC fallback and short-write preservation under ASan/UBSan");return 0;}
''')
 unitcard=work/'unit-card';unitcard.mkdir();exe=work/'test'
 subprocess.run(['cc','-std=gnu11','-Wall','-Wextra','-Werror','-fsanitize=address,undefined','-DPICO_HOST_SIMULATOR',f'-DWALLPAPER_CARD_ROOT="{unitcard}"','-I'+str(R/'tools/simulator/include'),'-I'+str(R/'main'),str(test),str(R/'main/wallpaper_preferences.c'),'-o',str(exe)],check=True)
 subprocess.run([str(exe)],check=True)
print('PASS: legacy NVS read, settings checked save under failed NVS, actual lock image, reboot, torn TF write, explicit default and untouched source images.')
