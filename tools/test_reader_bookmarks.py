#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exercise bookmark migration and high-index deletion through native reader controls."""
import json
import os
from pathlib import Path
import struct
import subprocess
import tempfile
import zlib

ROOT = Path(__file__).resolve().parents[1]
BINARY = ROOT / 'build/simulator/render'
BOOK = '/sdcard/books/Bookmarks.txt'
V1, V2, V3 = 0x52504D31, 0x52504D32, 0x52504D33


def tap(x, y):
    return f't,{x},{y},{x},{y}'


with tempfile.TemporaryDirectory(dir=ROOT / 'build', prefix='reader-bookmarks-') as temp:
    work = Path(temp)
    card = work / 'card'
    out = work / 'build/simulator'
    nvs = out / 'nvs/rp_marks'
    nvs.mkdir(parents=True)
    (card / 'books').mkdir(parents=True)
    book = card / 'books/Bookmarks.txt'
    book.write_text('竹林里的灯光渐渐暗了，远处的山仍看得清。\n' * 950)
    (out / 'titles.txt').touch()
    file_size = book.stat().st_size
    hashed = 2166136261
    for byte in BOOK.encode():
        hashed = ((hashed ^ byte) * 16777619) & 0xFFFFFFFF
    legacy_key = f'm_{hashed:08x}'
    key = f'v_{hashed:08x}'
    legacy = nvs / legacy_key
    store = card / '.readpico/records/rp_marks'
    slots = [store / f'{key}.{suffix}' for suffix in ('a', 'b')]
    env = {**os.environ, 'PICO_SIM_CARD_ROOT': str(card), 'ASAN_OPTIONS': 'detect_leaks=0'}

    def frame(page=0, panel=7, events='', **fault):
        run = subprocess.run([str(BINARY), 'book-1', BOOK, str(page), '48',
                              'build/simulator/frame.bin', 'build/simulator/titles.txt',
                              str(panel), '0', 'builtin', events], cwd=work,
                             env={**env, **fault}, text=True, capture_output=True, timeout=30, check=True)
        assert 'runtime error:' not in run.stderr and 'AddressSanitizer' not in run.stderr, run.stderr
        return json.loads(run.stdout)

    def payload(version, entries, path=BOOK):
        data = struct.pack('<IIHH288s', version, file_size, len(entries), 0, path.encode())
        data += b''.join(struct.pack('<HHII', chapter, 0, offset, saved) for chapter, offset, saved in entries)
        return data.ljust(588, b'\0') if version == V2 else data

    def current():
        generation, slot = max((struct.unpack_from('<I', slot.read_bytes(), 8)[0], slot)
                               for slot in slots if slot.is_file())
        return generation, slot.read_bytes()[40:]

    def put_slot(slot, generation, data, record_key=key):
        header = bytearray(struct.pack('<4sBBBBIIII16s', b'IFR1', 1, 0x42, 0, 2,
                                       generation, len(data), 0, 0, record_key.encode()))
        struct.pack_into('<I', header, 16, zlib.crc32(header + data))
        slot.write_bytes(header + data)

    positions = [frame(page, panel=0)['reader_offset'] for page in range(26)]
    assert len(set(positions)) == len(positions)
    legacy.write_bytes(struct.pack('<IIIH288s2x', V1, file_size, positions[1], 0, BOOK.encode()))
    assert frame()['reader_bookmark_count'] == 1 and not any(slot.exists() for slot in slots)
    state = frame()
    _, height, rows = state['reader_controls_geometry']
    row_y = lambda row: 220 + row * height + height // 2
    assert frame(events=tap(200, row_y(2)))['reader_offset'] == positions[1]

    entries = [(0, offset, 1704067200 + i) for i, offset in enumerate(positions[:24])]
    original = payload(V2, entries)
    legacy.write_bytes(original)
    assert frame()['reader_bookmark_count'] == 24 and not any(slot.exists() for slot in slots)
    for index, (_, offset, _) in enumerate(entries):
        page, row = divmod(25 - index, rows)
        events = ';'.join([tap(610, 1050)] * page + [tap(200, row_y(row))])
        assert frame(events=events)['reader_offset'] == offset

    add = tap(200, row_y(0))
    first_slot = f'/sdcard/.readpico/records/rp_marks/{key}.a'
    for fault in ({'PICO_TEST_FSYNC_FAIL': '1'}, {'PICO_TEST_RENAME_FAIL_TO': first_slot}):
        assert frame(24, events=add, **fault)['reader_bookmark_count'] == 24
        assert not any(slot.exists() for slot in slots) and legacy.read_bytes() == original
    assert frame(24, events=add)['reader_bookmark_count'] == 25
    generation, stored = current()
    assert struct.unpack_from('<I', stored)[0] == V3 and len(stored) == 300 + 25 * 12
    assert stored[300:588] == original[300:] and legacy.read_bytes() == original
    # A downgraded firmware can still write a legacy TF record without replacing V3.
    legacy_slot = store / f'{legacy_key}.a'
    put_slot(legacy_slot, 1, payload(V2, entries[:1]), legacy_key)
    assert frame()['reader_bookmark_count'] == 25 and current()[1] == stored
    baseline = frame(24, panel=0)
    resumed = frame(-1, panel=0)
    assert (resumed['pages'], resumed['reader_offset']) == (baseline['pages'], positions[24])

    # Fill the middle with distinct source offsets, then add the 96th mark through the UI.
    extra = [(0, positions[23] + 3 * (i + 1), 1704067300 + i) for i in range(71)]
    full_prefix = entries + extra
    put_slot(slots[1], generation + 1, payload(V3, full_prefix))
    assert frame(24, events=add, PICO_TEST_FOPEN_WRITE_FAIL=first_slot)['reader_bookmark_count'] == 95
    assert frame(24, events=add)['reader_bookmark_count'] == 96
    _, full = current()
    frame(25)
    before = (out / 'frame.bin').read_bytes()[180 * 342:216 * 342]
    assert frame(25, events=add)['reader_bookmark_count'] == 96 and current()[1] == full
    assert (out / 'frame.bin').read_bytes()[180 * 342:216 * 342] != before

    # The first visible entry is the last saved; delete it, then delete entry 33 on a later list page.
    edit, confirm = tap(200, row_y(1)), tap(510, 630)
    assert frame(events=';'.join([edit, tap(200, row_y(2)), confirm]))['reader_bookmark_count'] == 95
    assert current()[1] == payload(V3, full_prefix)
    page, row = divmod(95 - 1 - 32 + 2, rows)
    events = ';'.join([edit] + [tap(610, 1050)] * page + [tap(200, row_y(row)), confirm])
    assert frame(events=events)['reader_bookmark_count'] == 94
    assert current()[1] == payload(V3, full_prefix[:32] + full_prefix[33:])

    # A valid envelope with the wrong owner is an error, not an empty bookmark collection.
    generation, _ = current()
    wrong_owner = payload(V3, entries, '/sdcard/books/Other.txt')
    put_slot(slots[1], generation + 1, wrong_owner)
    assert frame(events=add)['reader_bookmark_count'] == 0 and current()[1] == wrong_owner

    # An interim V3 under the old key is still readable and migrated only on edit.
    for slot in slots:
        slot.unlink(missing_ok=True)
    old_v3 = payload(V3, [(0, positions[1], 0)])
    put_slot(legacy_slot, 2, old_v3, legacy_key)
    assert frame()['reader_bookmark_count'] == 1
    assert not any(slot.exists() for slot in slots)
    assert frame(1, events=add)['reader_bookmark_count'] == 0
    assert current()[1] == payload(V3, []) and legacy_slot.read_bytes()[40:] == old_v3
    assert frame()['reader_bookmark_count'] == 0

    # Replacing a same-path book of different size invalidates its old offsets.
    with book.open('a') as replaced:
        replaced.write('新版新增的一段。\n')
    file_size = book.stat().st_size
    assert frame(3, events=add)['reader_bookmark_count'] == 1
    assert current()[1][:300] == payload(V3, [(0, 0, 0)])[:300]
    assert struct.unpack_from('<I', current()[1], 304)[0] == frame(3, panel=0)['reader_offset']

print('PASS V1/V2 and interim V3, downgrade writes, lazy migration, write failures, resume, limit, deletion, replacement and owner guard')
