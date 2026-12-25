#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Production appearance handler with real fonts, decoder, renderer and persistent NVS on an isolated card.
中文：真实配置/字体/图片/排版与持久化回归，仅用隔离卡。/ English: Real configuration/font/image/layout persistence on an isolated card.
"""
from pathlib import Path
import json,os,shutil,struct,subprocess,tempfile,zlib
ROOT=Path(__file__).resolve().parents[1]
def png(w,h):
 def chunk(kind,data):return struct.pack('>I',len(data))+kind+data+struct.pack('>I',zlib.crc32(kind+data))
 return b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>IIBBBBB',w,h,8,0,0,0,0))+chunk(b'IDAT',zlib.compress((b'\0'+bytes([180])*w)*h))+chunk(b'IEND',b'')
with tempfile.TemporaryDirectory(prefix='appearance-',dir=ROOT/'build') as tmp:
 work=Path(tmp);card=work/'card';out=work/'build/simulator';out.mkdir(parents=True);(out/'titles.txt').touch()
 for folder in ['fonts','banner pic','pictures','markdown']:(card/folder).mkdir(parents=True)
 shutil.copyfile(ROOT/'assets/fonts/PicoSans-Medium.ttf',card/'fonts/PicoSans-Medium.ttf')
 (card/'banner pic/test.png').write_bytes(png(684,300));(card/'pictures/lock.png').write_bytes(png(684,1216));(card/'banner pic/bad.png').write_bytes(b'not a picture')
 def call(op='get',body=None,raw=None,fault=False,cancel=False,tf_fault=False,commit_fault=False):
  env={**os.environ,'PICO_SIM_CARD_ROOT':str(card),'PICO_SIM_EDITOR_OP':op,'PICO_SIM_EDITOR_JSON':raw if raw is not None else json.dumps(body or {},ensure_ascii=False)}
  if fault:env['PICO_TEST_NVS_SET_FAIL']='banner_v1'
  if commit_fault:env['PICO_TEST_NVS_COMMIT_FAIL']='always'
  if tf_fault:env['PICO_TEST_WALLPAPER_WRITE_FAIL']='1'
  if cancel:env['PICO_SIM_EDITOR_CANCEL']='1'
  p=subprocess.run([str(ROOT/'build/simulator/render'),'web-appearance','/sdcard/test.txt','0','48','build/simulator/reply.bin','build/simulator/titles.txt','0','','builtin'],cwd=work,env=env,capture_output=True,text=True,timeout=30)
  assert p.returncode==0,p.stderr
  meta=json.loads(p.stdout);reply=(out/'reply.bin').read_bytes()
  return meta['status'],reply if meta['pixels'] else json.loads(reply)
 code,first=call();assert code==200 and first['widgets'][0]['banner']['size']==66 and 'show_date' not in first['widgets'][0]['banner']
 payload={**first['widgets'][0]['banner'],'revision':first['revision'],'slot':0,'text':'自由阅读','font':'/sdcard/fonts/PicoSans-Medium.ttf','background':True,'image':'/sdcard/banner pic/test.png','date_y':20,'text_y':90,'valign':0}
 code,preview=call('preview',payload);assert code==200 and len(preview)==684*320//2
 # Legacy date fields have no effect; moving the quote changes native pixels.
 moved_date={**payload,'date_y':120};moved_text={**payload,'text_y':170}
 assert call('preview',{**moved_date,'show_date':True})[1]==preview
 assert call('preview',moved_text)[1]!=preview
 assert call()[1]['revision']==first['revision']
 code,saved=call('banner',payload);assert code==200 and saved['widgets'][0]['banner']['text']=='自由阅读' and saved['revision']!=first['revision']
 assert call('banner',payload)[0]==409
 baseline=call()[1];payload.update(revision=baseline['revision'])
 for changes,status in [({'size':121},400),({'text_y':297},400),({'align':4},400),({'valign':3},400),({'text':'一\n二\n三\n四\n五'},400),({'text':'好'*64},400),({'font':'/sdcard/fonts/missing.ttf'},422),({'font':'/sdcard/fonts/bad.ttf'},422),({'image':'/sdcard/banner pic/bad.png'},422),({'image':'/sdcard/../outside.png'},400)]:
  (card/'fonts/bad.ttf').write_bytes(b'not a font');body={**payload,**changes};assert call('banner',body)[0]==status,(changes,call('banner',body));assert call()[1]['revision']==baseline['revision']
 assert call('banner',raw=json.dumps(payload)[:-1]+',"size":96}')[0]==400
 assert call('banner',raw=json.dumps(payload)[:-1]+',"text":"bad\\u0000text"}')[0]==400
 body={**payload,'text':'一二三四五六七八九十'*6,'size':120};assert call('preview',body)[0]==422
 assert call()[1]['revision']==baseline['revision']
 assert call('banner',{**payload,'text':'失败时不应保存'},fault=True)[0]==500
 assert call()[1]['revision']==baseline['revision']
 assert call('banner',{**payload,'text':'取消时不应保存'},cancel=True)[0]==503
 assert call()[1]['revision']==baseline['revision']
 assert call('banner',{**payload,'text':'\U0010ffff'})[0]==422
 (card/'fonts/font.otf').write_bytes(b'not supported');assert not any(f['name'].endswith('.otf') for f in call()[1]['fonts'])
 code,wall=call('wallpaper',{'revision':baseline['revision'],'path':'/sdcard/pictures/lock.png'});assert code==200 and wall['wallpaper']=='/sdcard/pictures/lock.png'
 (card/'pictures/second.png').write_bytes(png(684,1216))
 assert call('wallpaper',{'revision':wall['revision'],'path':'/sdcard/pictures/second.png'},tf_fault=True)[0]==500
 assert call()[1]['wallpaper']==wall['wallpaper']
 assert call('wallpaper',{'revision':wall['revision'],'path':'/sdcard/banner pic/bad.png'})[0]==422
 assert call()[1]['wallpaper']=='/sdcard/pictures/lock.png'
 assert call('banner',payload)[0]==409
 # New fonts remain hidden until explicit Save; compare actual file contents, not filenames.
 temp=card/'.web-fonts';temp.mkdir();token='a'*32;stage=temp/(token+'.ttf');staged='/sdcard/.web-fonts/'+stage.name
 shutil.copyfile(ROOT/'main/assets/builtin.ttf',stage)
 current=call()[1];body={**current['widgets'][0]['banner'],'revision':current['revision'],'slot':0,'font':staged,'text':'自由阅读','size':48,'text_y':90}
 assert call('preview',body)[0]==200
 assert call()[1]['revision']==current['revision']
 assert call('banner',body)[0]==422
 code,installed=call('banner',{**body,'sync_font':True,'font_name':'本地字体.ttf'});assert code==200,installed
 final=installed['widgets'][0]['banner']['font'];assert final.startswith('/sdcard/fonts/') and '.web-fonts' not in final
 assert (card/final.removeprefix('/sdcard/')).read_bytes()==stage.read_bytes()
 assert call('font-match',{'path':staged})[1]['path']==final
 assert call('font-release',{'path':staged})[0]==200 and not stage.exists()
 assert call('font-release',{'path':final})[0]==400
 duplicate=temp/('b'*32+'.ttf');shutil.copyfile(card/'fonts/PicoSans-Medium.ttf',duplicate)
 assert call('font-match',{'path':'/sdcard/.web-fonts/'+duplicate.name})[1]['path']=='/sdcard/fonts/PicoSans-Medium.ttf'
 stage.write_bytes(b'corrupt font');body.update(revision=installed['revision'])
 assert call('preview',body)[0]==422
 assert call('preview',{**body,'show_text':False})[0]==422
 assert call()[1]['revision']==installed['revision']
 # 中文：读取坏快照不导出默认设置，也不允许网页覆盖。/ English: corrupted snapshots neither export defaults nor permit web overwrite.
 config=out/'nvs/if_content/banner_v1';good=config.read_bytes();config.write_bytes(b'broken snapshot')
 assert call()[0]==500
 assert call('banner',{**installed['widgets'][0]['banner'],'revision':installed['revision'],'slot':0})[0]==500
 assert config.read_bytes()==b'broken snapshot';config.write_bytes(good)
 # 中文：set已落盘而commit报错是未确认，不盲目覆盖回旧值。/ English: committed-set/failed-commit is unconfirmed, not permission to overwrite the old value again.
 uncertain={**installed['widgets'][0]['banner'],'revision':installed['revision'],'slot':0,'text':'已写入但确认失败'}
 assert call('banner',uncertain,commit_fault=True)[0]==500
 assert call()[1]['widgets'][0]['banner']['text']==uncertain['text']
 # Changing one preference or banner on B must preserve all of A.
 before=call()[1]
 assert [widget['kind'] for widget in before['widgets']]==[0,1]
 current=before
 for setting,value in [('kind',2),('sunday',True),('show_lunar',False),('target',130),('kind',0)]:
  body={'revision':current['revision'],'slot':1,'setting':setting,'value':value}
  status,current=call('widget',body)
  assert status==200 and current['widgets'][1][setting]==value
  assert current['widgets'][0]==before['widgets'][0]
  assert call('widget',body)[0]==409
 assert current['widgets'][1]['sunday'] and not current['widgets'][1]['show_lunar'] and current['widgets'][1]['target']==130
 assert call('widget',{'revision':current['revision'],'slot':1,'setting':'target','value':125})[0]==400
 assert call('widget',{'revision':current['revision'],'slot':2,'setting':'kind','value':1})[0]==400
 assert call('widget',{'revision':current['revision'],'slot':1,'setting':'kind','value':1},cancel=True)[0]==503
 banner_b={**current['widgets'][1]['banner'],'revision':current['revision'],'slot':1}
 assert call('preview',banner_b)[0]==200
 banner_b.update(text='第二处横幅',image='/sdcard/banner pic/test.png')
 status,after=call('banner',banner_b)
 assert status==200 and after['widgets'][1]['banner']['text']=='第二处横幅'
 assert after['widgets'][0]==before['widgets'][0] and call()[1]==after
 (card/'banner pic/too-wide.png').write_bytes(png(301,100))
 too_wide={**banner_b,'revision':after['revision'],'image':'/sdcard/banner pic/too-wide.png'}
 assert call('preview',too_wide)[0]==422 and call('banner',too_wide)[0]==422
 assert call()[1]==after
 home_env={**os.environ,'PICO_SIM_CARD_ROOT':str(card),'PICO_SIM_HOME_DAY':'20733'}
 result=subprocess.run([str(ROOT/'build/simulator/render'),'baseline-home','','0','48','build/simulator/home.bin',
                        'build/simulator/titles.txt','0',','.join(['60']*30),'builtin',''],
                       cwd=work,env=home_env,capture_output=True,text=True,check=True)
 assert json.loads(result.stdout)['home_widgets']==[0,0]
 home=(out/'home.bin').read_bytes()[376*342:696*342]
 preview=call('preview',{**banner_b,'revision':after['revision']})[1]
 differing_rows=[i for i in range(320) if home[i*342:(i+1)*342]!=preview[i*342:(i+1)*342]]
 assert set(differing_rows)<= {0,1},differing_rows[:35]
 print('PASS: native A/B appearance persistence and Home parity, date-free 4bpp preview, font and wallpaper validation, stale revision and write failure recovery')
