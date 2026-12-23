#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Verify native storage totals, capacity ticks and navigation on a private TF card."""
import json
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def tap(x, y):
    return f't,{x},{y},{x},{y}'


def tone(frame, x, y):
    return (frame[y*342+x//2] >> (4*(x%2))) & 15


with tempfile.TemporaryDirectory(prefix='storage-overview-',dir=ROOT/'build') as temporary:
    work = Path(temporary)
    card, out = work/'card', work/'build/simulator'
    out.mkdir(parents=True)
    (out/'titles.txt').touch()
    files = {
        'books/One.epub': 100, 'books/Sub/Two.TXT': 200, 'books/.ignored.epub': 1000,
        'books/Other.bin': 500, 'markdown/One.md': 120, 'markdown/Sub/Two.md': 130,
        'markdown/attachments/Photo.jpg': 250, 'markdown/attachments/Unlisted.md': 500,
        'markdown/attachments/Attachment': 50,
        'fonts/One.ttf': 350, 'fonts/Unsupported.otf': 500,
        'pictures/banner pic/Example.png': 400, 'pictures/wallpaper/Example.JPEG': 450,
        'banner pic/Existing.png': 210, 'dictionaries/Example.ifdict': 550,
        '.readpico/ime/pinyin.ifdict': 600,
    }
    for name, size in files.items():
        destination = card/name
        destination.parent.mkdir(parents=True,exist_ok=True)
        destination.write_bytes(b'x'*size)
    (card/'excerpts').mkdir()
    for index in range(100):
        (card/f'books/Sub/more{index:03}.txt').write_bytes(b'm')

    def render(*events, first=False, absent=False):
        env = {**os.environ,'PICO_SIM_CARD_ROOT':str(card)}
        if first: env['PICO_SIM_STORAGE_FIRST_FRAME']='1'
        if absent: env['PICO_SIM_CARD_ABSENT']='1'
        args = [str(ROOT/'build/simulator/render'),'files-0','','-1','48',
                str(out/'frame.bin'),str(out/'titles.txt'),'0','0','builtin',';'.join(events)]
        process = subprocess.run(args,cwd=work,env=env,capture_output=True,text=True,timeout=30,check=True)
        return json.loads(process.stdout),(out/'frame.bin').read_bytes()

    tile = tap(130,236)
    first_state, initial = render(tile,first=True)
    assert first_state['files_view']==7 and first_state['files_folder']==-1
    assert any(x['count']==-1 for x in first_state['files_storage_usage'])
    state, frame = render(tile)
    assert [(x['count'],x['bytes']) for x in state['files_storage_usage']]==[
        (102,400),(2,1050),(1,350),(3,1060),(1,550)]
    assert frame!=initial
    expected = [38+i*608//67 for i in range(68)]
    for i, center in enumerate(expected):
        assert tone(frame,center,279)==(0 if i<9 else 6)
        for x in (center-2,center+2):
            assert tone(frame,x,279)==(0 if i<9 else 15)
    nvs = out/'nvs/read_pico'
    nvs.mkdir(parents=True,exist_ok=True)
    for language in (0,1):
        (nvs/'language').write_bytes(bytes([language]))
        ink_counts = []
        for size in (100,120,140,160):
            (nvs/'sys_size').write_bytes(bytes([size]))
            scaled_state, scaled = render(tile)
            assert scaled_state['system_size']==size and scaled_state['system_language']==language
            assert all(tone(scaled,x,1077)==15 for x in range(36,648))
            assert tone(scaled,340,931)!=15
            # Capacity, category name, count and Browse all files must all follow the selected preset.
            regions = ((36,310,200,253), (105,420,343,387), (105,420,390,435), (105,575,1000,1056))
            counts = tuple(sum(tone(scaled,x,y)<12 for x in range(left,right) for y in range(top,bottom))
                           for left,right,top,bottom in regions)
            assert all(counts) and (not ink_counts or all(a < b for a,b in zip(ink_counts[-1],counts)))
            ink_counts.append(counts)
        (nvs/'sys_size').unlink()
    (nvs/'language').unlink()
    for i, category in enumerate(state['files_storage_usage']):
        entry = tap(260,383+i*122)
        opened, _ = render(tile,entry)
        assert opened['files_folder']==3 and opened['files_dir']==category['path']
        assert render(tile,entry,'k,1,0,0,0')[0]['files_view']==7
    browse = tap(260,1028)
    listing, _ = render(tile,browse)
    assert listing['files_dir']=='/sdcard'
    notes = {item['path']: item['note'].strip('\x1e\x1f') for item in listing['files_items']}
    assert notes['/sdcard/dictionaries'] == '离线词典目录'
    assert notes['/sdcard/excerpts'] == '阅读摘录目录'
    assert render(tile,browse,tap(55,88))[0]['files_view']==7
    assert render(tile,'k,1,0,0,0')[0]['files_view']==0
    no_card, empty_frame = render(tile,tap(260,383),absent=True)
    assert no_card['files_view']==7 and all(x['count']==-1 for x in no_card['files_storage_usage'])
    assert all(tone(empty_frame,x,279)==15 for x in expected)
    fonts = tap(260,627)
    listing, _ = render(tile,fonts)
    y = 190 + listing['files_row_height']//2
    selection = f'l,150,{y},150,{y}'
    actions, _ = render(tile,fonts,selection)
    x, y, width, height = actions['files_card_geometry'][7:11]
    copy = tap(x+width+width//2,y+height//2)
    updated, _ = render(tile,fonts,selection,copy,'k,1,0,0,0','k,1,0,0,0')
    assert updated['files_view']==7 and updated['files_storage_usage'][2]['count']==2
    assert updated['files_storage_usage'][2]['bytes']==700
    assert updated['files_storage_usage'][:2] == state['files_storage_usage'][:2]
    print('Storage overview: bilingual typography at four presets, footer rule, first frame, nested totals, capacity ticks, navigation, media absence and copy refresh passed')
