#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# 中文：实际C代码在独立进程间保存/恢复，覆盖内部存储失败、双槽损坏和旧备份。
# English: Real C persistence across fresh processes, covering NVS failure, slot corruption and legacy backups.
from pathlib import Path
import json,os,shutil,struct,subprocess,tempfile
R=Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory(prefix='progress-sd-',dir=R/'build') as tmp:
    base=Path(tmp);card=base/'card';card.mkdir();out=base/'build/simulator';out.mkdir(parents=True)
    binary=base/'progress'
    flags=['cc','-std=gnu11','-Wall','-Wextra','-Werror','-Wno-unused-parameter','-Wno-unused-function',
        '-fsanitize=address,undefined','-fno-omit-frame-pointer','-ffunction-sections','-fdata-sections',
        '-DPICO_SIM_CARD_PATH="unused"','-include','tools/simulator/fs.h']
    for inc in ('tools/simulator/include','main','main/book','main/ui') : flags+=['-I'+inc]
    sources=['tools/progress_sd_host_test.c','main/book/book_progress.c','main/book/book_history_backup.c',
        'main/book/content_library.c','main/book/record_store.c','tools/simulator/fs.c','tools/simulator/nvs.c']
    subprocess.run(flags+sources+['-Wl,-dead_strip','-o',str(binary)],cwd=R,check=True)
    env={**os.environ,'PICO_SIM_CARD_ROOT':str(card)}
    def run(*args,extra=None,ok=True):
        p=subprocess.run([str(binary),*map(str,args)],cwd=base,env={**env,**(extra or {})},capture_output=True,text=True)
        assert (p.returncode==0)==ok,(args,p.returncode,p.stdout,p.stderr)
        assert 'Sanitizer' not in p.stderr,p.stderr
        return p.stdout.split('err=')[0].strip()
    def key(path):
        h=2166136261
        for v in path.encode():h=((h^v)*16777619)&0xffffffff
        return f'b_{h:08x}'
    def fixture(path,pct,seq):
        ns=out/'nvs/rp_books';ns.mkdir(parents=True,exist_ok=True)
        data=bytearray(24);data[:4]=b'RPB\2';struct.pack_into('<I',data,4,1000)
        data[14]=48;data[15]=pct;struct.pack_into('<I',data,16,seq)
        b=path.encode()+b'\0';struct.pack_into('<H',data,22,len(b));(ns/key(path)).write_bytes(data+b)
        (ns/'seq').write_bytes(struct.pack('<I',seq));(ns/'last').write_bytes(b)
        return ns
    old='/sdcard/books/旧书.epub';new='/sdcard/markdown/新文档.md';book='/sdcard/books/新书.epub'
    ns=fixture(old,23,90)
    assert '23 90' in run('load',old,1000)
    assert old in run('list')
    # 构造曾包含进度的旧备份，验证恢复只读取它，不覆盖卡上的续读记录。
    # Construct a legacy backup with progress and verify it cannot overwrite card resume records.
    legacy_fields = [(0x42, key(old)), (0x04, 'seq'), (0x21, 'last')]
    stream = bytearray()
    for kind, name in legacy_fields:
        data = (ns/name).read_bytes()
        stream.extend(struct.pack('<BB16sH', 0, kind, name.encode(), len(data)) + data)
    checksum = 2166136261
    for byte in stream:
        checksum = ((checksum ^ byte) * 16777619) & 0xffffffff
    legacy_backup = b'RPHIST1\0' + stream + b'\xff' + bytes(19) + struct.pack('<HI', len(legacy_fields), checksum)
    before={p.name:p.read_bytes() for p in ns.iterdir() if p.is_file()}
    failing={'PICO_TEST_NVS_COMMIT_FAIL':'always'}
    run('save',new,37,345,2000,extra=failing)
    run('save',book,62,567,3000,extra=failing)
    assert before=={p.name:p.read_bytes() for p in ns.iterdir() if p.is_file()}
    assert '37 91' in run('load',new,2000) and '62 92' in run('load',book,3000)
    assert run('last')==book
    assert not run('load',book,3001)
    assert len(run('list').splitlines())==3
    recovery=card/'.readpico/records/rp_books'
    run('archive',book,extra={'PICO_TEST_FSYNC_FAIL':'1'},ok=False)
    assert not list(recovery.glob('conflict-*'))
    run('archive',book)
    archived,=recovery.glob('conflict-*.bin')
    recovered=archived.read_bytes()
    assert recovered[:4]==b'IFR1' and recovered[40:48]==b'IFPC\x01\x2e\x30\x00'
    assert struct.unpack_from('<IIIIQQ',recovered,48)==(3001,3,578,0,0x123456789abcdef0,1700000000)
    assert recovered[80:]==book.encode()+b'\0'
    run('archive',book,extra={'PICO_TEST_FSYNC_FAIL':'1'})
    assert list(recovery.glob('conflict-*'))==[archived] and archived.read_bytes()==recovered
    assert '62 92' in run('load',book,3000) and run('last')==book
    run('save',new,55,789,2000,extra=failing)
    assert '55 93' in run('load',new,2000) and run('last')==new
    # 短写损坏非最新槽，重启后保留上一个完整位置；下一次重试可修复。
    # A short inactive-slot write leaves the previous position intact across a restart; retries recover.
    run('save',new,77,999,2000,extra={'PROGRESS_FAULT':'write','PROGRESS_FAULT_AT':'2'},ok=False)
    assert '55 93' in run('load',new,2000)
    run('save',new,78,1000,2000);assert '78 95' in run('load',new,2000)
    run('save',new,79,1001,2000,extra={'PROGRESS_FAULT':'sync','PROGRESS_FAULT_AT':'2'},ok=False)
    assert '79 96' in run('load',new,2000) # 完整但未确认成功，允许读回；调用方仍应保留dirty。
    # Both damaged slots never fall back to stale legacy NVS; deletion mirrors tombstones.
    run('save',old,45,500,1000)
    store=card/'.readpico/progress';slots=[store/f'{key(old)}.{suffix}' for suffix in ('a','b')]
    for f in slots:f.write_bytes(b'torn')
    assert not run('load',old,1000) and old not in run('list',ok=False)
    # Forget must not erase unknown/corrupt owner records without validation.
    run('forget',old,ok=False)
    for f in slots:f.unlink()
    run('forget',old)
    slots[0].write_bytes(b'torn')
    assert not run('load',old,1000) and old not in run('list',ok=False)
    run('save',book,66,600,3000);run('set-last',new);run('forget',book)
    assert run('last')==new and not run('load',book,3000)
    # 新旧备份都不会改动进度、近期排序及序列。/ New and legacy restores leave progress and recency intact.
    run('backup');run('save',new,88,1100,2000);run('restore')
    assert '88 ' in run('load',new,2000) and run('last')==new
    intact={path.name:path.read_bytes() for path in store.iterdir() if path.is_file()}
    (out/'history.bin').write_bytes(legacy_backup);run('restore')
    assert intact=={path.name:path.read_bytes() for path in store.iterdir() if path.is_file()}
    assert not run('load',old,1000) and run('last')==new
    listed = run('list',ok=False)
    assert new in listed and book not in listed
    run('save',new,24,400,2000);assert '24 ' in run('load',new,2000)
    run('forget',new);assert not run('last')
    # A card write failure must be reported, not silently sent to full internal storage.
    (store/'seq.a').unlink(missing_ok=True);(store/'seq.b').unlink(missing_ok=True)
    fault={'PICO_TEST_FOPEN_WRITE_FAIL':'/sdcard/.readpico/progress/seq.a'}
    run('save',book,12,100,3000,extra=fault,ok=False)
    run('save',book,12,100,3000)
    old_seq=int(run('load',book,3000).split()[2])
    run('retire',book,12,100,3000,old_seq,extra={'PICO_TEST_FSYNC_FAIL':'1'},ok=False)
    assert run('load',book,3000).endswith(f'12 {old_seq} 2 100')
    run('save',book,28,300,3000)
    new_seq=int(run('load',book,3000).split()[2])
    run('retire',book,12,100,3000,old_seq)
    assert run('load',book,3000).endswith(f'28 {new_seq} 2 300')
    run('retire',book,28,300,3000,new_seq)
    assert not run('load',book,3000) and book not in run('list',ok=False)
    assert any(p.read_bytes()[45]==28 for p in recovery.glob('conflict-*.bin'))
    run('retire',book,28,300,3000,new_seq)
    print('PASS: fresh-process SD resume/recency; NVS unwritable; old-NVS migration; size guards; short-write/sync faults; CRC/tombstones; old/new backups leave progress unchanged; no silent fallback.')
