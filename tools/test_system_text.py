# SPDX-License-Identifier: Apache-2.0
"""Four type presets and real production settings routing over private TF/NVS. / 四档文字及实际设置路由，隔离TF/NVS。"""
from pathlib import Path
import json, os, shutil, subprocess, tempfile
ROOT=Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory(dir=ROOT/'build',prefix='system-text-') as tmp:
    work=Path(tmp);card=work/'card';out=work/'build/simulator';out.mkdir(parents=True)
    for folder in ('books','markdown','fonts','font','pictures'):(card/folder).mkdir(parents=True)
    (card/'markdown/较长的中文文档标题与English.md').write_text('# 标题\n\n这是阅读正文。\n'*200)
    (card/'books/Test.txt').write_text('Chapter\n\n'+('reading text '*1000))
    font=ROOT/'assets/fonts/PicoSans-Medium.ttf';shutil.copy2(font,card/'fonts/PicoSans-Medium.ttf');shutil.copy2(font,card/'font/Custom.ttf')
    (out/'titles.txt').write_text('')
    env={**os.environ,'PICO_SIM_CARD_ROOT':str(card)}
    def render(native,events='',aux=0):
        result=subprocess.run([str(ROOT/'build/simulator/render'),native,'/sdcard/books/Test.txt',str(aux),'48','build/simulator/frame.bin','build/simulator/titles.txt','0','0','builtin',events,''],cwd=work,env=env,text=True,capture_output=True,timeout=30)
        assert result.returncode==0,(native,result.stderr)
        return json.loads(result.stdout),(out/'frame.bin').read_bytes()
    info,_=render('settings-0');g=info['settings_geometry'];y=g[0]+g[4]//2
    assert render('settings-0',f't,300,{y},300,{y}')[0]['settings_page']==5
    reader=None; title_pixels=[]
    for i,size in enumerate((100,120,140,160)):
        x=108+156*i
        state,frame=render('settings-5',f't,{x},300,{x},300')
        assert state['settings_page']==5 and state['system_size']==size
        assert render('settings-5')[0]['system_size']==size
        state,frame=render('book-8');assert state['document_count']==1
        def ink(x,y): return ((frame[y*342+x//2]>>(4 if x%2 else 0))&15)<10
        title_pixels.append(sum(ink(x,y) for y in range(148,236) for x in range(52,420)))
        state,frame=render('book-1')
        if reader is None:reader=frame
        else:assert frame[80*342:]==reader[80*342:],'UI text preset must not change reading body or controls'
        # 两组共用绘制和点击坐标，额外条目可以翻页。 / Both groups share layout and touch rows, including overflow pages.
        info,_=render('settings-0');g=info['settings_geometry']
        top,group_y,pager_y,rows,step=g[:5]
        assert rows>=7
        device=f't,505,{g[1]},505,{g[1]};'
        next_settings=f't,620,{pager_y},620,{pager_y};'
        for group,pages in (('',(5,None,19,9,45,46,None,38,20,36)),(device,(2,35,34,None,14,24,27,11,13))):
            for index,page in enumerate(pages):
                if page is None:continue
                page_index,row=divmod(index,rows)
                y=top+row*step+step//2
                prefix=group+next_settings*page_index
                state,_=render('settings-0',prefix+f't,300,{y},300,{y}')
                assert state['settings_page']==page,(size,index,page,state['settings_page'])
        assert render('settings-27','t,180,958,180,958')[0]['settings_page']==28
        assert render('settings-27','t,500,958,500,958')[0]['settings_page']==12
        assert render('settings-27','t,500,958,500,958;t,60,105,60,105')[0]['settings_page']==27
        assert render('settings-27','t,342,1064,342,1064')[0]['settings_page']==39
        assert render('settings-27','t,342,1064,342,1007')[0]['settings_page']==27
        assert render('settings-27','t,60,105,60,105')[0]['settings_page']==0
        for native in ('settings-0','settings-20','files-0','book-8','settings-9','settings-24','transfer-2'):
            render(native)
    assert title_pixels[3]>title_pixels[0],title_pixels
    # 配网来源决定返回设置或传书选择，密码取消先回无线网络。/ Settings context survives password cancellation and returns to Settings.
    assert render('transfer-2','t,60,110,60,110',3)[0]['route']==3
    assert render('transfer-2','k,1,0,0,0',3)[0]['route']==3
    assert render('transfer-2','k,0,0,0,0',3)[0]['route']==-1
    assert render('transfer-3','t,60,110,60,110',3)[0]['transfer_view']==2
    assert render('transfer-2','t,60,110,60,110',1)[0]['transfer_view']==0
    assert render('settings-7')[0]['settings_page']==0
    assert render('settings-6')[0]['settings_page']==5
    assert render('settings-8')[0]['settings_page']==9
    info,_=render('settings-5');top,step=info['settings_geometry'][6:8]
    y=top+(step-12)//2
    assert render('settings-5',f't,300,{y},300,{y}')[0]['system_font_path']==''
    assert render('settings-5',f't,300,{y+step},300,{y+step}')[0]['system_font_path']=='/sdcard/fonts/PicoSans-Medium.ttf'
    assert render('settings-5')[0]['system_font_path']=='/sdcard/fonts/PicoSans-Medium.ttf'
    for i in range(20):
        shutil.copyfile(ROOT/'main/assets/builtin.ttf',card/f'fonts/Pager-{i:02}.ttf')
    prev='t,64,1092,64,1092'
    next_page='t,620,1092,620,1092'
    _, first=render('settings-5')
    _, second=render('settings-5',next_page)
    body=slice(top*342,1136*342)
    assert first[body]!=second[body]
    assert render('settings-5',prev)[1][body]==first[body]
    assert render('settings-5',next_page+';'+prev)[1][body]==first[body]
    assert render('settings-5','t,620,1092,342,1092')[1][body]==first[body]
    assert render('settings-5','k,2,0,0,0')[1][body]==second[body]
    assert render('settings-24','t,510,380,510,380')[0]['settings_page']==24
    assert render('settings-9')[0]['settings_page']==9
print('PASS: four presets/persistence, bigger document titles, unchanged reading pixels, font selection and pagination, two settings groups, firmware info/local update navigation, retired-page migration')
