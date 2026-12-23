# SPDX-License-Identifier: Apache-2.0
"""Exercise the app-grid editor through native gestures with isolated preview settings."""
import json
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
DEFAULT = bytes((1, 2, 3, 4, 5, 6, 7, 0, 0))
TOP_ROW = ((114, 236), (342, 236), (570, 236))


def touch(x, y, kind="t"):
    return f"{kind},{x},{y},{x},{y}"


with tempfile.TemporaryDirectory(prefix="apps-layout-", dir=ROOT/"build") as temp:
    work = Path(temp)
    build = work/"build/simulator"
    build.mkdir(parents=True)
    card = work/"card"
    card.mkdir()
    listing = build/"titles.txt"
    listing.touch()
    frame = build/"frame.bin"
    layout = build/"nvs/read_pico/app_tiles"
    env = {**os.environ, "PICO_SIM_CARD_ROOT": str(card)}

    def render(*events, fault=False):
        result = subprocess.run(
            [ROOT/"build/simulator/render", "files-0", "", "-1", "48", frame,
             listing, "0", "0", "builtin", ";".join(events), ""],
            cwd=work, capture_output=True, text=True, env={
                **env, **({"PICO_TEST_NVS_SET_FAIL": "app_tiles"} if fault else {})
            }, timeout=30, check=True,
        )
        return json.loads(result.stdout)

    def pixel_tones(box):
        x, y, width, height = box
        image = frame.read_bytes()
        return {(image[j*342 + i//2] >> (4*(i%2))) & 15
                for j in range(y, y+height) for i in range(x, x+width)}

    def pixels(image, box):
        x, y, width, height = box
        assert x % 2 == 0 and width % 2 == 0
        return b"".join(image[row*342 + x//2:row*342 + (x+width)//2]
                        for row in range(y, y+height))

    hold_storage = touch(*TOP_ROW[0], kind="l")
    left, up, down, right = (touch(x, 1080) for x in (204, 296, 388, 480))
    previous_page, next_page = (touch(x, 1080) for x in (88, 596))
    dismiss = "k,1,0,0,0"
    next_grid = "k,2,0,0,0"
    close = touch(630, 1000)

    render()
    unselected = frame.read_bytes()
    assert render(hold_storage)["route"] == -1
    selected = frame.read_bytes()
    for box in ((40, 144, 152, 120), (20, 276, 188, 52)):
        assert 0 in pixel_tones(box)
        assert pixels(selected, box) == pixels(unselected, box)
    for box in ((268, 144, 152, 120), (248, 276, 188, 52)):
        assert min(pixel_tones(box)) == 9
        assert pixels(selected, box) != pixels(unselected, box)
    assert 0 in pixel_tones((270, 969, 144, 42))
    assert pixel_tones((24, 969, 180, 42)) == {15}
    render(touch(114, 863, "l"))
    bottom_label = (20, 902, 188, 48)
    assert 0 in pixel_tones(bottom_label)
    assert pixels(frame.read_bytes(), bottom_label) == pixels(unselected, bottom_label)
    render(hold_storage)
    assert 0 not in pixel_tones((24, 1038, 128, 76))
    assert 0 not in pixel_tones((170, 1042, 68, 68))
    assert 0 in pixel_tones((532, 1038, 128, 76))
    assert 0 in pixel_tones((446, 1042, 68, 68))
    assert render(hold_storage, previous_page, left, up, next_grid)["route"] == -1
    assert not layout.exists()
    assert render(touch(570, 863, "l"), right)["route"] == -1 and not layout.exists()
    assert render(hold_storage, dismiss, touch(*TOP_ROW[0]))["files_view"] == 7
    assert render(hold_storage, close, touch(*TOP_ROW[1]))["route"] == 5

    failed = render(hold_storage, right, fault=True)
    assert not layout.exists() and failed["files_notice"]
    assert render(hold_storage, right, down)["route"] == -1
    selected_after_move = frame.read_bytes()
    assert layout.read_bytes()[:9] == bytes((2, 5, 3, 4, 1, 6, 7, 0, 0))
    render()
    after_move = frame.read_bytes()
    for box in ((268, 457, 152, 120), (248, 589, 188, 52)):
        assert 0 in pixel_tones(box)
        assert pixels(selected_after_move, box) == pixels(after_move, box)
    assert render(touch(*TOP_ROW[0]))["route"] == 5  # A fresh simulated boot reads the layout.
    assert render(touch(342, 549, "l"), up, left, dismiss, touch(*TOP_ROW[0]))["files_view"] == 7
    assert layout.read_bytes()[:9] == DEFAULT

    # Storage moves to an empty slot, leaving the source cell available.
    assert render(hold_storage, next_page, next_page, dismiss, touch(*TOP_ROW[0]))["files_view"] == 7
    moved = layout.read_bytes()
    assert moved[0] == 0 and moved[9] == 1 and not any(moved[18:])
    assert render(touch(*TOP_ROW[0]))["route"] == -1
    assert render(next_grid, touch(*TOP_ROW[0]))["files_view"] == 7

    # If the matching cell is in use, use the next free cell on the target page.
    render(touch(*TOP_ROW[1], kind="l"), left, next_page, dismiss)
    moved = layout.read_bytes()
    assert moved[9:11] == bytes((1, 2))
    render(next_grid, hold_storage, previous_page, dismiss)
    assert layout.read_bytes()[0] == 1
    render(next_grid, touch(*TOP_ROW[1], kind="l"), previous_page, dismiss)
    assert layout.read_bytes()[:9] == DEFAULT and not any(layout.read_bytes()[9:])

    # Unknown IDs, duplicates, and old gaps leave every available app reachable once.
    layout.write_bytes(bytes((2, 2, 255, 0, 0, 0, 0, 0, 0)))
    assert render(touch(*TOP_ROW[0]))["route"] == 5
    render(touch(*TOP_ROW[0], kind="l"), right)
    assert sorted(slot for slot in layout.read_bytes() if slot) == list(range(1, 8))

print("PASS app layout: centered title, selection contrast, arrows and disabled states, touch/KEY2 dismissal, persistence, page creation/removal, fault and invalid preference recovery.")
