#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exercise first-install setup using native production UI and isolated card/settings."""

import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
FONT = "PicoSans-Medium.ttf"
tap = lambda x, y: f"t,{x},{y},{x},{y}"
tick = "n,1,0,0,0"
start = tap(342,1016)
next_page = tap(501,1136)
previous_page = tap(183,1136)


def crop(frame, x, y, width, height):
    return b"".join(frame[row*342+x//2:row*342+(x+width)//2] for row in range(y,y+height))


def exercise(language, install_resources, no_card=False):
    with tempfile.TemporaryDirectory(prefix="first-setup-",dir=ROOT/"build") as folder:
        work = Path(folder)
        card = work/"card"
        out = work/"build/simulator"
        marker = out/"nvs/if_install/IFINK_SETUP_V1"
        marker.parent.mkdir(parents=True)
        for name in ("fonts", "books", "markdown"):
            (card/name).mkdir(parents=True)
        (work/"titles.txt").touch()
        fixtures = {"PICO_SIM_CARD_ROOT": str(card)}
        if no_card:
            fixtures["PICO_SIM_CARD_ABSENT"] = "1"
        if install_resources:
            shutil.copyfile(ROOT/"assets/fonts"/FONT,work/FONT)
            shutil.copyfile(ROOT/"build/keyboard-dictionary/versioned/pinyin.ifdict",work/"pinyin.ifdict")
            fixtures.update(PICO_SIM_STANDARD_FONT_SOURCE=FONT,PICO_SIM_INPUT_DICTIONARY_SOURCE="pinyin.ifdict")

        def render(events="", online=False, view="first-setup", text="", **fault):
            env = {**os.environ,**fixtures,**fault}
            if online:
                env["PICO_SIM_STANDARD_FONT_WIFI"] = "1"
            args = [str(ROOT/"build/simulator/render"),view,text,"0","48",
                    "build/simulator/frame.bin","titles.txt","0","0","builtin",events]
            result = subprocess.run(args,cwd=work,env=env,capture_output=True,text=True,check=True,timeout=30)
            return json.loads(result.stdout)

        assert render()["first_setup_page"] == -1
        if not install_resources and not no_card:
            assert render(view="font-probe",text="我们更推荐您使用内置的网盘服务，")["builtin_text_covered"]
        marker.write_bytes(bytes([3]))
        assert render()["first_setup_page"] == -1
        marker.write_bytes(bytes([2]))
        assert render()["first_setup_page"] == 2  # Resume a pre-timezone install already at WiFi.
        marker.write_bytes(bytes([1]))
        assert render()["first_setup_page"] == 0
        assert render(tick)["first_setup_page"] == 0
        assert render(tick+";"+tick)["first_setup_page"] == 1
        pick = tap(186 if language == 0 else 501,691)
        zone_modify = tap(342,822)
        language_file = out/"nvs/read_pico/language"
        choose_language = ";".join((tick,tick,pick))
        assert render(choose_language)["first_setup_page"] == 1
        assert marker.read_bytes() == bytes([1]) and not language_file.exists()
        assert render(choose_language + ";" + next_page,
                      PICO_TEST_NVS_SET_FAIL="language")["first_setup_page"] == 1
        assert marker.read_bytes() == bytes([1]) and not language_file.exists()
        # Chinese can accept the preselected language directly.
        if language == 0:
            choose_language = ";".join((tick,tick))
        result = render(choose_language + ";" + next_page)
        assert result["first_setup_page"] == 5, result["first_setup_page"]
        assert marker.read_bytes() == bytes([4])
        zone_file = out/"nvs/read_pico/time_zone"
        assert not zone_file.exists()
        assert language_file.read_bytes() == bytes([language])
        assert render()["first_setup_page"] == 5  # Resume at the timezone summary.
        assert render(previous_page,PICO_TEST_NVS_SET_FAIL="IFINK_SETUP_V1")["first_setup_page"] == 5
        assert render(previous_page)["first_setup_page"] == 1
        assert marker.read_bytes() == bytes([1])
        assert render(choose_language + ";" + next_page)["first_setup_page"] == 5
        assert render(next_page, PICO_TEST_NVS_SET_FAIL="time_zone")["first_setup_page"] == 5
        assert marker.read_bytes() == bytes([4]) and not zone_file.exists()
        assert render(tap(350,320))["first_setup_page"] == 5
        regions, north_america, new_york = tap(360,693), tap(320,881), tap(350,748)
        assert render(zone_modify)["first_setup_page"] == 7
        assert render(zone_modify + ";k,1,0,0,0")["first_setup_page"] == 5
        assert render(zone_modify + ";" + regions)["first_setup_page"] == 6
        assert render(zone_modify + ";" + regions + ";k,1,0,0,0")["first_setup_page"] == 7
        assert render(";".join((zone_modify,regions,next_page,next_page)))["first_setup_page"] == 5
        choose = ";".join((zone_modify,regions,north_america,new_york))
        if language == 1:
            assert render(choose)["first_setup_page"] == 5 and not zone_file.exists()
            assert render(choose + ";" + next_page, PICO_TEST_NVS_SET_FAIL="IFINK_SETUP_V1")["first_setup_page"] == 5
            assert zone_file.read_bytes() == b"America/New_York\0"
            assert marker.read_bytes() == bytes([4]) and render()["first_setup_page"] == 5
            expected = b"America/New_York\0"
        else:
            if not install_resources and not no_card:
                city_on_next_page = ";".join((zone_modify,"k,2,0,0,0",tap(350,748)))
                assert render(city_on_next_page)["first_setup_page"] == 5
                assert not zone_file.exists()
            expected = b"Asia/Shanghai\0"
        assert render(next_page)["first_setup_page"] == 8
        assert zone_file.read_bytes() == expected and marker.read_bytes() == bytes([5])
        assert render()["first_setup_page"] == 8
        assert render(online=True)["first_setup_page"] == 8
        assert render(next_page,PICO_TEST_NVS_SET_FAIL="IFINK_SETUP_V1")["first_setup_page"] == 8
        assert marker.read_bytes() == bytes([5])
        assert render(next_page)["first_setup_page"] == 9
        assert marker.read_bytes() == bytes([6])
        assert render()["first_setup_page"] == 9
        assert render(previous_page)["first_setup_page"] == 8
        assert marker.read_bytes() == bytes([5])
        assert render(";".join((previous_page,next_page,next_page,next_page)))["first_setup_page"] == 2
        assert marker.read_bytes() == bytes([2])
        assert render(previous_page)["first_setup_page"] == 9
        assert marker.read_bytes() == bytes([6])
        assert render(next_page)["first_setup_page"] == 2
        assert render(start)["route"] == 5
        if install_resources:
            assert render(online=True)["first_setup_page"] == 3
            assert render(";".join((start,tick,tick,tick)),online=True)["first_setup_page"] == 3
            assert (card/"fonts"/FONT).is_file()
            assert (card/"system/ime/pinyin.ifdict").exists() == (language == 0)
            # A second entry sees the installed resources and skips their downloads.
            assert render(online=True)["first_setup_page"] == 3
        if no_card:
            assert render(online=True)["first_setup_page"] == 3
            assert render(start,online=True)["route"] == -1
        online = install_resources or no_card
        if not online:
            assert render(next_page)["first_setup_page"] == 3
            assert marker.read_bytes() == bytes([2])
        events = next_page if online else ";".join((next_page,next_page))
        assert render(events,online=online,PICO_TEST_NVS_SET_FAIL="IFINK_SETUP_V1")["first_setup_page"] == 4
        assert marker.read_bytes() == bytes([2])
        assert render(events,online=online)["route"] == 0
        assert marker.read_bytes() == bytes([3])
        after = render()
        assert after["first_setup_page"] == -1
        assert after["standard_font_setup"][0] == 0 and after["dictionary_setup"][0] == 0


def exercise_preview(language, online):
    # 走网页所用的回放入口，检查跨应用跳转和演练存储。/ Cover web replay routing and private storage.
    sys.path.insert(0,str(ROOT/"tools/simulator"))
    from first_setup_preview import FirstSetupPreview
    demo = FirstSetupPreview(ROOT,ROOT/"build/simulator")
    try:
        def assert_layout(previous=True, following=True):
            frame = demo.frame.read_bytes()
            assert crop(frame,266,282,152,152) == logo
            for x, drawn in ((36,previous),(354,following)):
                assert any(b != 255 for b in crop(frame,x,1096,294,80)) == drawn
            return frame

        assert demo.info["first_setup_page"] == 0
        logo = crop(demo.frame.read_bytes(),266,282,152,152)
        assert any(b != 255 for b in logo)
        assert_layout(previous=False)
        for page in (0,1):
            demo.due = 0
            demo.poll()
            assert demo.info["first_setup_page"] == page
        assert_layout()
        demo.input(previous_page)
        assert demo.info["first_setup_page"] == 0 and demo.due is None
        assert_layout(previous=False)
        demo.input(next_page)
        assert demo.info["first_setup_page"] == 1
        if language:
            demo.input(tap(501,691))
        folder_frame = cloud_frame = None
        for page in (5,8,9,2):
            demo.input(next_page)
            assert demo.info["first_setup_page"] == page
            frame = assert_layout()
            if page == 8:
                folder_frame = frame
            elif page == 9:
                cloud_frame = frame
        for x in (82,234,388,540):
            assert any(b != 255 for b in crop(folder_frame,x,660,60,64))
        for x in (168,420):
            assert any(b != 255 for b in crop(cloud_frame,x,832,96,96))
        demo.input(start)
        assert demo.info["first_setup_wifi"]
        assert_layout()
        demo.input(previous_page)
        assert not demo.info["first_setup_wifi"] and demo.info["first_setup_page"] == 2
        demo.input(start)
        assert demo.info["first_setup_wifi"]
        if online:
            demo.input(tap(342,730))
            assert not demo.info["first_setup_wifi"] and demo.info["first_setup_page"] == 3
            assert_layout()
            demo.input(start)
            assert demo.due is not None
            for _ in range(3):
                if demo.due is not None:
                    demo.due = 0
                    demo.poll()
            assert demo.due is None
        else:
            demo.input(next_page)
            assert not demo.info["first_setup_wifi"] and demo.info["first_setup_page"] == 3
            assert_layout()
        demo.input(next_page)
        assert demo.info["first_setup_preparing"] and demo.info["first_setup_page"] >= 0
        assert demo.due is not None
        preparing_frame = assert_layout(previous=False,following=False)
        subprocess.run([str(demo.render_tool),"upgrade-splash","","0","48",
                        "build/simulator/upgrade.bin","build/simulator/titles.txt","0","0","builtin"],
                       cwd=demo.work,env=demo.env,check=True,capture_output=True,timeout=30)
        assert preparing_frame == (demo.work/"build/simulator/upgrade.bin").read_bytes()
        demo.input(previous_page)
        demo.input(next_page)
        assert demo.frame.read_bytes() == preparing_frame
        for elapsed in range(1,5):
            demo.due = 0
            demo.poll()
            assert demo.info["first_setup_preparing"] == (elapsed < 4)
        assert demo.info["first_setup_page"] == -1 and demo.state()["screen"] == "baseline-home"
        assert (demo.work/"card/fonts"/FONT).is_file() == online
        assert (demo.work/"card/system/ime/pinyin.ifdict").is_file() == (online and language == 0)
    finally:
        demo.close()
    assert not demo.work.exists()


if __name__ == "__main__":
    exercise(0,False)
    exercise(0,False,no_card=True)
    exercise(0,True)
    exercise(1,True)
    exercise_preview(0,True)
    exercise_preview(1,True)
    exercise_preview(0,False)
    print("PASS: upgrade bypass, language and timezone, resumable folders and cloud pages, shared logo and footer, WiFi entry/return/skip, resource downloads, no-card exit and completion")
