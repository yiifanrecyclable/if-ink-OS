# SPDX-License-Identifier: Apache-2.0
"""Replay first-install setup with a private SD card and local resource fixtures."""

import json
import os
import shutil
import subprocess
import tempfile
import time
from pathlib import Path


class FirstSetupPreview:
    def __init__(self, root: Path, build: Path):
        self.sandbox = tempfile.TemporaryDirectory(prefix="first-setup-", dir=build)
        self.work = Path(self.sandbox.name)
        self.render_tool = build / "render"
        self.frame = self.work / "frame.bin"
        self.events = []
        self.version = 0
        self.due = None
        self.info = {}
        self.env = {**os.environ, "PICO_SIM_FIRST_SETUP_DEMO": "1",
                    "PICO_SIM_CARD_ROOT": str(self.work / "card")}
        for key in ("PICO_SIM_STANDARD_FONT_WIFI", "PICO_SIM_DOWNLOAD_SAVED_WIFI",
                    "PICO_SIM_CARD_ABSENT", "PICO_SIM_FRESH_FONT_SETUP",
                    "PICO_SIM_INPUT_DICTIONARY_MANIFEST"):
            self.env.pop(key, None)
        try:
            for key, source in (
                ("PICO_SIM_STANDARD_FONT_SOURCE", root / "assets/fonts/PicoSans-Medium.ttf"),
                ("PICO_SIM_INPUT_DICTIONARY_SOURCE", root / "build/keyboard-dictionary/versioned/pinyin.ifdict"),
            ):
                self.env.pop(key, None)
                if source.is_file():
                    shutil.copyfile(source, self.work / source.name)
                    self.env[key] = source.name
            self.render()
        except Exception:
            self.close()
            raise

    def close(self):
        self.sandbox.cleanup()

    def render(self, event=None):
        events = self.events if event is None else [*self.events, event]
        for folder in ("build", "card"):
            path = self.work / folder
            if path.exists():
                shutil.rmtree(path)
        build = self.work / "build/simulator"
        seed = build / "nvs/if_install/IFINK_SETUP_V1"
        seed.parent.mkdir(parents=True)
        seed.write_bytes(bytes([1]))
        for folder in ("books", "markdown/attachments", "fonts", "dictionaries", "excerpts",
                       "pictures/banner pic", "pictures/wallpaper", "pictures/reading covers"):
            (self.work / "card" / folder).mkdir(parents=True, exist_ok=True)
        (build / "titles.txt").touch()
        output = build / "frame.bin"
        result = subprocess.run(
            [str(self.render_tool), "first-setup-demo", "", "0", "48", "build/simulator/frame.bin",
             "build/simulator/titles.txt", "0", "0", "builtin", ";".join(events)],
            cwd=self.work, env=self.env, capture_output=True, text=True, timeout=30,
        )
        if result.returncode or output.stat().st_size != 684 * 1216 // 2:
            raise ValueError("首次装机引导演练渲染失败")
        info = json.loads(result.stdout)
        output.replace(self.frame)
        self.events = events
        self.info = info
        self.version += 1
        self.due = time.monotonic() + 1 if info["first_setup_tick"] else None

    def input(self, event):
        if self.info["first_setup_page"] >= 0 and not self.info["first_setup_preparing"]:
            if len(self.events) >= 250:
                raise ValueError("首次装机演练操作过多，请重新开始")
            self.render(event)

    def poll(self):
        if self.due is not None and time.monotonic() >= self.due:
            self.render("n,0,0,0,0")

    def state(self):
        finished = self.info["first_setup_page"] < 0
        message = ("首次装机引导已完成。点击顶部「退出演练」返回日常预览。" if finished else
                   "选择 Pico-demo-1 可直接连接，其余演示网络可输入任意至少 8 位的密码。"
                   if self.info["first_setup_wifi"] else "")
        return {
            "first_setup_active": True,
            "first_setup_page": self.info["first_setup_page"],
            "first_setup_wifi": self.info["first_setup_wifi"],
            "screen": "baseline-home" if finished else "first-setup",
            "view_label": ("首次装机后的首页" if finished else "系统正在准备"
                           if self.info["first_setup_preparing"] else "首次装机引导"),
            "version": f"setup-{self.work.name}-{self.version}",
            "message": message,
            "document_zoom": False,
            "open_cloud_config": False,
        }
