#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Check timezone conversion and its settings page using the production C code."""
import ctypes as ct
from datetime import datetime, timezone
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile
from zoneinfo import ZoneInfo

from gen_time_zones import CITIES

ROOT = Path(__file__).resolve().parents[1]


def epoch(iso):
    return int(datetime.fromisoformat(iso).replace(tzinfo=timezone.utc).timestamp())


def check_rules(work):
    lib = work / "zone.so"
    subprocess.run(["cc", "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-shared", "-fPIC",
                    "main/time_zone.c", "-o", lib], cwd=ROOT, check=True)
    zones = ct.CDLL(str(lib))
    zone_ptr = ct.POINTER(ct.c_uint16)
    zones.app_zone_parse.argtypes = (ct.c_char_p, zone_ptr)
    zones.app_zone_parse.restype = ct.c_bool
    zones.app_zone_offset.argtypes = (ct.c_uint16, ct.c_int64)
    zones.app_zone_offset.restype = ct.c_int
    zones.app_zone_day.argtypes = (ct.c_uint16, ct.c_int64)
    zones.app_zone_day.restype = ct.c_uint32
    zones.app_zone_to_utc.argtypes = (ct.c_uint16, ct.c_int64, ct.c_int, ct.POINTER(ct.c_int64))
    zones.app_zone_to_utc.restype = ct.c_bool

    def parse(name):
        code = ct.c_uint16()
        assert zones.app_zone_parse(name.encode(), ct.byref(code)), name
        return code.value

    def expect_offset(name, iso, expected):
        assert zones.app_zone_offset(parse(name), epoch(iso)) == expected, (name, iso)

    def to_utc(name, wall, preferred):
        utc = ct.c_int64()
        if zones.app_zone_to_utc(parse(name), epoch(wall), preferred, ct.byref(utc)):
            return utc.value
        return None

    expect_offset("Asia/Shanghai", "2026-06-18T20:00:00", 480)
    expect_offset("Asia/Kathmandu", "2026-06-18T20:00:00", 345)
    expect_offset("Australia/Lord_Howe", "2026-04-04T14:59:59", 660)
    expect_offset("Australia/Lord_Howe", "2026-04-04T15:00:00", 630)
    expect_offset("Europe/London", "2026-03-29T00:59:59", 0)
    expect_offset("Europe/London", "2026-03-29T01:00:00", 60)
    expect_offset("America/New_York", "2026-03-08T06:59:59", -300)
    expect_offset("America/New_York", "2026-03-08T07:00:00", -240)
    expect_offset("Pacific/Chatham", "2026-07-01T00:00:00", 765)
    expect_offset("Pacific/Kiritimati", "2026-07-01T00:00:00", 840)
    expect_offset("UTC-09:30", "2026-07-01T00:00:00", -570)
    expect_offset("UTC-12:00", "2026-07-01T00:00:00", -720)
    expect_offset("UTC+14:00", "2026-07-01T00:00:00", 840)
    for invalid in ("UTC-00:00", "UTC-12:15", "UTC+14:15", "UTC+02:10", "Europe/Invalid"):
        assert not zones.app_zone_parse(invalid.encode(), ct.byref(ct.c_uint16()))
    assert to_utc("America/New_York", "2026-03-08T02:30:00", -300) is None
    assert to_utc("America/New_York", "2026-11-01T01:30:00", -240) == epoch("2026-11-01T05:30:00")
    assert to_utc("America/New_York", "2026-11-01T01:30:00", -300) == epoch("2026-11-01T06:30:00")
    assert to_utc("Australia/Lord_Howe", "2026-10-04T02:15:00", 630) is None
    assert to_utc("UTC+05:45", "2026-06-18T00:10:00", 0) == epoch("2026-06-17T18:25:00")
    utc = epoch("2026-06-18T14:00:00")
    assert zones.app_zone_day(parse("UTC+14:00"), utc) == zones.app_zone_day(parse("UTC-12:00"), utc) + 1

    # Cross-check the whole catalog against the corresponding host IANA release.
    version = re.search(r"tzdb ([\w-]+)", (ROOT / "main/time_zone_data.inc").read_text())[1]
    zoneinfo = Path("/usr/share/zoneinfo/tzdata.zi")
    if zoneinfo.exists() and zoneinfo.read_text().splitlines()[0].split()[2] == version:
        dates = [datetime(year, month, 15, tzinfo=timezone.utc)
                 for year in (2024, 2026, 2037, 2050, 2099) for month in range(1, 13)]
        for _, group in CITIES:
            for name, _, _ in group:
                reference = ZoneInfo(name)
                code = parse(name)
                for utc in dates:
                    expect = int(utc.astimezone(reference).utcoffset().total_seconds()) // 60
                    assert zones.app_zone_offset(code, int(utc.timestamp())) == expect, (name, utc)
    print("PASS timezone rules: full city catalog, DST gaps/overlaps, fractional offsets and date-line rollover")


def check_ui(work):
    build = work / "build/simulator"
    card = work / "card"
    build.mkdir(parents=True)
    card.mkdir()
    (build / "titles.txt").touch()
    sample = card / "untouched.txt"
    sample.touch()
    before = sample.stat().st_mtime_ns
    key = build / "nvs/read_pico/time_zone"
    env = {**os.environ, "PICO_SIM_CARD_ROOT": str(card)}

    def render(*events, view="settings-2", **fault):
        out = subprocess.run(
            [ROOT / "build/simulator/render", view, "", "0", "48", "build/simulator/frame.bin",
             "build/simulator/titles.txt", "0", "0", "builtin", ";".join(events), ""],
            cwd=work, env={**env, **fault}, check=True, timeout=30, capture_output=True, text=True,
        )
        return json.loads(out.stdout)

    def tap(x, y):
        return f"t,{x},{y},{x},{y}"

    picker, europe, asia, fixed = tap(360, 670), tap(360, 340), tap(360, 230), tap(360, 856)
    first, second = tap(360, 230), tap(360, 340)
    assert render()["settings_page"] == 2 and not key.exists()
    assert render(picker)["settings_page"] == 42
    assert render(picker, europe)["settings_page"] == 43
    assert render(picker, europe, first, PICO_TEST_NVS_SET_FAIL="time_zone")["settings_page"] == 43
    assert not key.exists()
    assert render(picker, europe, first)["settings_page"] == 2
    assert key.read_bytes() == b"Europe/London\0"
    assert render(picker, europe, "k,1,0,0,0")["settings_page"] == 42
    assert render(picker, "k,1,0,0,0")["settings_page"] == 2
    assert render(picker, asia, "k,2,0,0,0", second)["settings_page"] == 2
    assert key.read_bytes() == b"Asia/Ho_Chi_Minh\0"
    assert render(picker, fixed, tap(155, 576), tap(465, 670))["settings_page"] == 44
    assert key.read_bytes() == b"Asia/Ho_Chi_Minh\0"
    assert render(picker, fixed, tap(155, 576), tap(465, 670), tap(350, 1050))["settings_page"] == 2
    assert key.read_bytes() == b"UTC+06:15\0"
    assert render(picker, view="settings-2")["settings_page"] == 42
    assert render(tap(501, 438))["settings_page"] == 3
    assert render(tap(183, 438))["settings_notice"] == "正在获取网络时间…"
    gap = render(tap(342, 438))
    assert gap["settings_page"] == 2 and not gap["settings_notice"]
    crossed = render("t,183,438,501,438")
    assert crossed["settings_page"] == 2 and not crossed["settings_notice"]
    assert not render()["status_show_date"]
    choices=((160, 864, 128),(342, 864, 3),(525, 864, 0),(253, 948, 5),(430, 948, 6))
    for x,y,choice in choices:
        selected=render(tap(x,y))
        assert selected["status_date_format"] == choice, (x,y,selected["status_date_format"])
        assert selected["status_show_date"] == (choice != 128)
        assert render()["status_date_format"] == choice
    assert render(tap(160,864), PICO_TEST_NVS_SET_FAIL="status_date")["status_date_format"] == 6
    assert render(tap(160,864))["status_date_format"] == 128
    date_key = key.with_name("status_date")
    for legacy, expected in ((1,0),(2,0),(4,3),(0x82,128),(0x84,128)):
        date_key.write_bytes(bytes([legacy]))
        assert render()["status_date_format"] == expected
    key.write_bytes(b"Invalid/City\0")
    assert render(picker, asia, first)["settings_page"] == 2
    assert key.read_bytes() == b"Asia/Shanghai\0"
    assert sample.stat().st_mtime_ns == before
    print("PASS timezone UI: region paging, KEY2 back, offline selection, fixed offset, reboot, storage failure")


with tempfile.TemporaryDirectory(prefix="time-zone-", dir=ROOT / "build") as tmp:
    base = Path(tmp)
    check_rules(base)
    check_ui(base)
