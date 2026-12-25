# SPDX-License-Identifier: Apache-2.0
"""Exercise the production pager pages using isolated preview storage."""
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
RENDER = ROOT / "build/simulator/render"
WAIT = "n,900,0,0,0"


def tap(x, y):
    return f"t,{x},{y},{x},{y}"


def run_check(work):
    build = work / "build/simulator"
    build.mkdir(parents=True)
    card = work / "card"
    books = card / "books"
    books.mkdir(parents=True)
    book = "Pager sample.txt"
    (books / book).write_text(("Chapter one\n\n" + "Page turner test text. " * 48 + "\n\n") * 20)
    listing = build / "titles.txt"
    listing.touch()
    frame = build / "frame.bin"
    env = {**os.environ, "PICO_SIM_CARD_ROOT": str(card), "PICO_SIM_BLE_PAGER_LINKED": "1"}

    def draw(view="settings-38", *events, page=0):
        result = subprocess.run(
            [RENDER, view, f"/sdcard/books/{book}", str(page), "48", frame, listing,
             "0", "0", "builtin", ";".join(events)],
            cwd=work, env=env, capture_output=True, text=True, check=True, timeout=30,
        )
        return json.loads(result.stdout)

    def pager(*events):
        state = draw("settings-38", *events)
        assert state["settings_page"] == 38
        return state["ble_pager"]

    def icon_pixels():
        pixels = frame.read_bytes()
        return b"".join(pixels[y * 342 + 220:y * 342 + 269] for y in range(15, 42))

    top, _, pager_y, rows, step = draw("settings-0")["settings_geometry"][:5]
    page, row = divmod(7, rows)
    entry = draw("settings-0", *([tap(620, pager_y)] * page), tap(300, top + row * step + step // 2))
    assert entry["settings_page"] == 38 and entry["ble_pager"]["connected"], entry
    connected_pixels = icon_pixels()

    sound_down, sound_up = "j,0,0,0,0", "j,1,0,0,0"
    reader = draw("book-1", sound_up)
    assert reader["reader_page"] == 1 and not reader["reader_panel"]
    assert draw("book-1", sound_down, page=1)["reader_page"] == 0
    assert pager(tap(300, 646))["learning"] == 2
    assert pager(tap(300, 646), sound_up)["keymap"] == [0, 0xC00E9, 0]
    bound = draw("book-1", sound_up, sound_down, page=1)
    assert bound["reader_page"] == 1 and bound["reader_panel"] != 0
    assert not any(pager(tap(342, 895))["keymap"])
    assert pager(tap(300, 282))["reversed"]
    assert draw("book-1", sound_down)["reader_page"] == 1
    assert not pager(tap(300, 282))["reversed"]

    assert not pager(tap(170, 449))["connected"]
    assert icon_pixels() != connected_pixels
    assert draw("book-1", sound_up)["reader_page"] == 0
    assert pager(tap(170, 449))["connecting"]
    assert pager(tap(170, 449), WAIT)["connected"]
    assert not pager(tap(520, 449))["remembered"]
    assert pager(tap(170, 449))["scanning"]
    assert pager(tap(170, 449), WAIT)["devices"] == 1
    assert pager(tap(170, 449), WAIT, tap(260, 578))["connecting"]
    assert pager(tap(170, 449), WAIT, tap(260, 578), WAIT)["connected"]
    assert not pager(tap(320, 195))["enabled"]
    assert pager(tap(320, 195))["connected"]
    assert draw("settings-38", "k,1,0,0,0")["settings_page"] == 0


def run_replay_check(work):
    sys.path.insert(0,str(ROOT / "tools/simulator"))
    import server

    build = work / "build/simulator"
    build.mkdir(parents=True)
    (build / "render").symlink_to(RENDER)
    card = work / "card"
    card.mkdir()
    cloud = work / "cloud"
    cloud.mkdir()

    class OfflineCloud:
        def snapshot(self):
            return {"busy":False, "revision":0}

        def dismiss_folder_picker(self):
            pass

    with patch.multiple(server, ROOT=work, BUILD=build, CARD=card, BOOKS=work/"prototype", CLOUD_PRIVATE=cloud,
                        STORES={"nvs":build/"nvs","vfs":build/"vfs","card":card},
                        prepare=lambda _:None, CloudController=lambda **_:OfflineCloud()), \
         patch.object(server.Preview,"sources_signature",return_value="test"), \
         patch.dict(os.environ,PICO_SIM_CARD_ROOT=str(card)):
        preview = server.Preview(build_native=False)

        def click(x,y):
            return preview.action({"action":"gesture","type":"t","x":x,"y":y,"xx":x,"yy":y})["ble_pager"]

        def settle():
            assert preview.ble_pager_due
            preview.ble_pager_due = server.time.monotonic() - 1
            return preview.snapshot()["ble_pager"]

        screen = preview.action({"action":"view","view":"settings-38"})
        assert screen["ble_pager"]["connected"]
        assert click(300,646)["learning"] == 2
        result = preview.action({"action":"pager-key","button":1})
        assert result["ble_pager"]["keymap"][1] == 0xC00E9
        assert not click(520,449)["remembered"]
        assert click(170,449)["scanning"] and settle()["devices"] == 1
        assert click(260,578)["connecting"] and settle()["connected"]
        assert preview.action({"action":"view","view":"settings-38"})["ble_pager"]["connected"]


with tempfile.TemporaryDirectory(prefix="ble-pager-preview-", dir=ROOT / "build") as folder:
    work = Path(folder)
    run_check(work / "native")
    run_replay_check(work / "web")
print("PASS: settings entry, virtual connection, status icon, buttons, learning, reader gating, reverse/reset, disconnect, forget and re-pair.")
