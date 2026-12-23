#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exercise the book intro and staged restart through the native UI on an isolated TF card."""
import json
import os
from pathlib import Path
import struct
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
BOOK = '/sdcard/books/Restart.txt'
RESTART = 't,566,1105,566,1105'
CANCEL = 't,180,1120,180,1120'
CONFIRM = 't,510,1120,510,1120'
CONTINUE = 't,342,1105,342,1105'


with tempfile.TemporaryDirectory(dir=ROOT / 'build', prefix='book-intro-') as directory:
    work = Path(directory)
    card = work / 'card'
    out = work / 'build/simulator'
    out.mkdir(parents=True)
    (out / 'titles.txt').touch()
    (card / 'books').mkdir(parents=True)
    (card / 'books/Restart.txt').write_text('阅读测试。竹林里的灯光渐渐暗了，远处的山仍看得清。\n' * 900)
    env = {**os.environ, 'PICO_SIM_CARD_ROOT': str(card), 'PICO_TEST_FATFS_RENAME': '1'}

    def frame(view, page=0, events='', **fault):
        run = subprocess.run([str(ROOT / 'build/simulator/render'), view, BOOK, str(page), '48',
                              'build/simulator/frame.bin', 'build/simulator/titles.txt', '0', '0',
                              'builtin', events], cwd=work, env={**env, **fault},
                             text=True, capture_output=True, timeout=30, check=True)
        assert 'runtime error:' not in run.stderr and 'AddressSanitizer' not in run.stderr, run.stderr
        return json.loads(run.stdout)

    store = card / '.readpico/progress'

    def saved_slots():
        return {f.name: f.read_bytes() for f in store.glob('b_*')}

    # 点开前导页或未读书的“从头阅读”不会创建进度。
    # Opening the intro or touching disabled Restart creates no progress for an unread book.
    assert frame('book-10', events=f'{RESTART};{CONFIRM}')['book_view'] == 10
    assert saved_slots() == {}
    original = frame('book-1', page=6, events='w,2000,0,0,0')
    times = card / '.readpico/records/rp_ticket'
    durations = {slot: slot.read_bytes() for slot in times.glob('d_*')}
    assert len(durations) == 1
    assert struct.unpack_from('<I', next(iter(durations.values())), 44)[0] >= 1
    original_offset = original['reader_offset']
    assert original_offset > 0 and original['reader_progress'] > 0
    saved = saved_slots()
    assert len(saved) == 2
    inactive = min(saved, key=lambda key: struct.unpack_from('<I', saved[key], 8)[0])
    assert frame('book-10', events=f'{RESTART};{CANCEL}')['book_view'] == 10
    assert saved_slots() == saved
    assert frame('book-10', events=f'{RESTART};{CONFIRM}', PICO_TEST_FSYNC_FAIL='1')['book_view'] == 10
    assert saved_slots() == saved
    dest = f'/sdcard/.readpico/progress/{inactive}'
    assert frame('book-10', events=f'{RESTART};{CONFIRM}', PICO_TEST_FOPEN_WRITE_FAIL=f'{dest}.tmp')['book_view'] == 10
    assert saved_slots() == saved
    assert frame('book-10', events=f'{RESTART};{CONFIRM}', PICO_TEST_RENAME_FAIL_TO=dest)['book_view'] == 10
    assert frame('book-10', events=CONTINUE)['reader_offset'] == original_offset
    restarted = frame('book-10', events=f'{RESTART};{CONFIRM}')
    assert restarted['book_view'] == 1 and restarted['reader_offset'] == 0 and restarted['reader_progress'] == 0
    assert frame('book-10', events=CONTINUE)['reader_offset'] == 0
    assert not list(store.glob('*.tmp'))
    assert all(slot.read_bytes() == original for slot, original in durations.items())

print('PASS: read-only intro, disabled unread restart, cancel, TF write and rename failures, FAT replacement and persistent restart')
