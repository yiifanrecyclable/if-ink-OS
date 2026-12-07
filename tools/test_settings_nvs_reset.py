#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exercise the real settings confirmation on an isolated card and simulated NVS."""

import json
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def tap(x, y):
    return f"t,{x},{y},{x},{y}"


with tempfile.TemporaryDirectory(prefix="settings-nvs-reset-") as tmp:
    work = Path(tmp)
    card = work / "card"
    card.mkdir()
    book = card / "book.txt"
    book.write_text("keep")
    backup = card / "Pico-settings.backup"
    backup.write_bytes(b"keep")
    nvs = work / "build/simulator/nvs/read_pico"
    nvs.mkdir(parents=True)
    stored = nvs / "sys_size"
    stored.write_bytes(bytes([120]))
    (work / "titles.txt").write_text("")
    frame = work / "build/simulator/frame.bin"
    env = {**os.environ, "PICO_SIM_CARD_ROOT": str(card)}
    args = [str(ROOT / "build/simulator/render"), "settings-11", "/sdcard/none",
            "0", "48", "build/simulator/frame.bin", "titles.txt", "0", "0", "builtin"]

    def render(events="", **faults):
        result = subprocess.run(args + [events], cwd=work, env={**env, **faults},
                                capture_output=True, text=True, timeout=30, check=True)
        state = json.loads(result.stdout)
        assert state["settings_page"] == 11 and state["route"] == -1, state
        return frame.read_bytes(), result.stderr

    open_reset = tap(342, 871)
    plain, _ = render()
    modal, log = render(open_reset)
    assert modal != plain and "NVS reset:" not in log
    for cancel in (tap(500, 1080), tap(62, 240), tap(170, 1170), "k,1,0,0,0"):
        restored, log = render(open_reset + ";" + cancel)
        assert restored == plain and "NVS reset:" not in log, cancel
    dragged, log = render(open_reset + ";t,170,1080,500,1080")
    assert dragged == modal and "NVS reset:" not in log
    repeated, log = render(open_reset + ";" + open_reset)
    assert repeated == modal and "NVS reset:" not in log

    # 文件支撑的模拟 NVS 拒绝整分区擦除，校验真实 UI 的失败路径。
    # File-backed simulator NVS refuses partition erase, exercising the UI failure path.
    failure, log = render(open_reset + ";" + tap(170, 1080),
                          PICO_TEST_NVS_INIT_FAIL="1", PICO_SIM_CARD_ABSENT="1")
    assert "NVS reset:" in log, log
    assert failure != modal and failure != plain
    assert stored.read_bytes() == bytes([120])
    assert book.read_text() == "keep" and backup.read_bytes() == b"keep"

print("PASS: settings NVS confirmation, cancel/key/background, drag, no-card init failure and erase-failure feedback")
