#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exercise the real card index, hits, and corruption checks with a generated fixture."""

from pathlib import Path
import argparse
import hashlib
import json
import os
import re
import shutil
import struct
import subprocess
import tempfile
from zipfile import ZipFile

from build_ifdict import compile_dictionary

ROOT = Path(__file__).resolve().parents[1]

HARNESS = r"""
#include <assert.h>
#include <string.h>
#include "offline_dictionary.h"

int main(void) {
    char normalized[DICTIONARY_WORD_MAX];
    bool query_chinese;
    assert(dictionary_query_key("  Read   Up　",normalized,&query_chinese) && !query_chinese && !strcmp(normalized,"read up"));
    assert(dictionary_query_key("You’ll",normalized,&query_chinese) && !query_chinese && !strcmp(normalized,"you'll"));
    assert(dictionary_query_key("　阅读 ",normalized,&query_chinese) && query_chinese && !strcmp(normalized,"阅读"));
    assert(!dictionary_query_key(" 　",normalized,&query_chinese) && !normalized[0]);
    assert(!dictionary_query_key("\xc3\x28",normalized,&query_chinese));
    char name[DICTIONARY_NAME_MAX], word[DICTIONARY_WORD_MAX], definition[DICTIONARY_TEXT_MAX];
    assert(dictionary_catalog("en", "", name) == 4 && !strcmp(name, "0 Monolingual.ifdict"));
    assert(dictionary_catalog("en", "A.ifdict", name) == 4 && !strcmp(name, "B.ifdict"));
    assert(dictionary_catalog("en", "Broken.ifdict", name) == 4 && !strcmp(name, "0 Monolingual.ifdict"));
    assert(dictionary_catalog("zh", "", name) == 1 && !strcmp(name, "English Dictionary.ifdict"));
    assert(dictionary_catalog("ja", "", name) == 0 && !name[0]);
    dictionary_default("en", "", name);
    assert(!strcmp(name, "A.ifdict"));
    dictionary_default("en", "B.ifdict", name);
    assert(!strcmp(name, "B.ifdict"));
    dictionary_default("en", "0 Monolingual.ifdict", name);
    assert(!strcmp(name, "0 Monolingual.ifdict"));
    dictionary_default("en", "English Dictionary.ifdict", name);
    assert(!strcmp(name, "A.ifdict"));
    assert(dictionary_lookup("../A.ifdict", "reader", definition) == DICTIONARY_INVALID);
    assert(dictionary_lookup("Truncated.ifdict", "reader", definition) == DICTIONARY_INVALID);
    assert(dictionary_lookup("Invalid Language.ifdict", "reader", definition) == DICTIONARY_INVALID);
    assert(dictionary_lookup("Legacy.ifdict", "reader", definition) == DICTIONARY_INVALID);
    assert(dictionary_lookup("A.ifdict", "reader", definition) == DICTIONARY_FOUND);
    assert(!strcmp(definition, "阅读器"));
    assert(dictionary_lookup("A.ifdict", "no-match", definition) == DICTIONARY_NOT_FOUND);
    assert(!definition[0]);
    assert(dictionary_lookup("Broken.ifdict", "reader", definition) == DICTIONARY_INVALID);
    const char *text = "The Reader’s word 肩扛小猎枪。";
    assert(dictionary_lookup_at("A.ifdict", text, strlen(text), 7, word, definition) == DICTIONARY_FOUND);
    assert(!strcmp(word, "reader's") && !strcmp(definition, "读者的"));
    dictionary_range_t range;
    assert(dictionary_word_range(text, strlen(text), 7, word, &range));
    assert(range.start == 4 && range.end == 14);
    assert(dictionary_selection_key(text, strlen(text), (dictionary_range_t){4,19}, word));
    assert(!strcmp(word, "reader's word"));
    size_t han = (size_t)(strstr(text, "猎") - text);
    assert(dictionary_lookup_at("English Dictionary.ifdict", text, strlen(text), han, word, definition) == DICTIONARY_FOUND);
    assert(!strcmp(word, "小猎枪") && !strcmp(definition, "small shotgun"));
    assert(dictionary_lookup_at("English Dictionary.ifdict", text, strlen(text), han+1, word, definition) == DICTIONARY_NOT_FOUND);
    assert(!dictionary_word_at("abc, def", 8, 3, word));
    assert(!dictionary_word_at("Đ", strlen("Đ"), 0, word));
    char pinyin[96] = "Chong2 qing4\nChongqing\nlu:4 se4\ngreen";
    assert(dictionary_mark_pinyin(pinyin, sizeof(pinyin)));
    assert(!strcmp(pinyin, "Chóng qìng\nChongqing\nlǜ sè\ngreen"));
    char pronunciation[DICTIONARY_PRONUNCIATION_MAX];
    assert(dictionary_take_pronunciation(pinyin, true, pronunciation));
    assert(!strcmp(pronunciation, "[Chóng qìng]") && !strcmp(pinyin, "Chongqing\nlǜ sè\ngreen"));
    strcpy(definition, "[ˈriːdɪŋ]\nthe act of reading");
    assert(dictionary_take_pronunciation(definition, false, pronunciation));
    assert(!strcmp(pronunciation, "[ˈriːdɪŋ]") && !strcmp(definition, "the act of reading"));
    strcpy(definition, "[网络]\n网络释义");
    assert(!dictionary_take_pronunciation(definition, false, pronunciation));
    assert(!strcmp(definition, "[网络]\n网络释义"));
    char other[32] = "intact definition\nunchanged";
    assert(!dictionary_mark_pinyin(other, sizeof(other)));
    assert(!strcmp(other, "intact definition\nunchanged"));
}
"""


def test_index():
    with tempfile.TemporaryDirectory(prefix="pico-dictionary-") as directory:
        root = Path(directory)
        card = root / "dictionaries"
        card.mkdir()
        package = compile_dictionary([("Reader", "阅读器"), ("Reader’s", "读者的")],
                                     source_language="en",target_language="zh")
        chinese = compile_dictionary([("猎枪", "shotgun"), ("小猎枪", "small shotgun")],
                                     source_language="zh",target_language="en")
        second = compile_dictionary([("reader", "第二部词典")],source_language="en",target_language="zh")
        monolingual = compile_dictionary([("reader", "person who reads")],source_language="en",target_language="en")
        (card / "A.ifdict").write_bytes(package)
        (card / "B.ifdict").write_bytes(second)
        (card / "0 Monolingual.ifdict").write_bytes(monolingual)
        (card / "English Dictionary.ifdict").write_bytes(chinese)
        (card / "Truncated.ifdict").write_bytes(package[:-1])
        (card / ".draft.ifdict").write_bytes(package)
        (card / "Legacy.ifdict").write_bytes(b"IFDICT1\0" + package[8:])
        (card / "Invalid Language.ifdict").write_bytes(package[:16]+b"e?zh"+package[20:])
        broken = bytearray(package)
        for index in range(0, 2):
            struct.pack_into("<I", broken, 20 + 8 * index, 1)
        (card / "Broken.ifdict").write_bytes(broken)
        source = root / "test.c"
        source.write_text(HARNESS)
        binary = root / "test"
        subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror",
                        "-fsanitize=address,undefined", f'-DDICTIONARY_DIR="{card}"',
                        "-I", str(ROOT / "main/book"), str(source),
                        str(ROOT / "main/book/offline_dictionary.c"), "-o", str(binary)], check=True)
        subprocess.run([str(binary)], check=True)
    print("Offline dictionary: English, Han matching, catalog, and malformed card data passed")


def test_definition_wrapping():
    source = (ROOT / "main/ui/dictionary_definition_ui.h").read_text()
    wrapping = source[source.index("typedef struct {\n    const char *start"):]
    harness = r"""
#include <assert.h>
#include <string.h>
#include "book_hyphen.h"
#include "book_kinsoku.h"
static int ttf_text_width_px(int px, const char *text) {
    (void)px;
    return (int)strlen(text);
}
""" + wrapping + r"""
int main(void) {
    const char *english = "some characteristic patterns";
    const char *end = english + strlen(english);
    assert(dictionary_definition_english(english));
    assert(!dictionary_definition_english("pinyin and 中文"));
    dictionary_definition_line_t line = dictionary_definition_line(english, english, end, 42, 13, true, 1);
    assert(line.wrapped && line.hyphen && line.end - line.start == 12);
    assert(!strncmp(line.next, "eristic", 7));
    const char *plain = "a hard break\nsecond line";
    line = dictionary_definition_line(plain, plain, plain + strlen(plain), 42, 40, true, 1);
    assert(!line.wrapped && !line.hyphen && !strcmp(line.next, "second line"));
    const char *chinese = "中文释义，后续。";
    end = chinese + strlen(chinese);
    line = dictionary_definition_line(chinese, chinese, end, 42, 12, false, 0);
    assert(line.wrapped && !line.hyphen && !strcmp(line.next, "义，后续。"));
    line = dictionary_definition_line(chinese, line.next, end, 42, 12, false, 0);
    assert(!strcmp(line.next, "续。"));
    const char *closing = "这是释义，”下一句";
    end = closing + strlen(closing);
    line = dictionary_definition_line(closing, closing, end, 42, 15, false, 0);
    assert(!strcmp(line.next, "义，”下一句"));
    const char *mixed = "词语 ABC ,后续";
    line = dictionary_definition_line(mixed, mixed, mixed + strlen(mixed), 42, 10, false, 0);
    assert(!strcmp(line.next, "ABC ,后续"));
    const char *hard_break = "释义\n，保留原换行";
    line = dictionary_definition_line(hard_break, hard_break,
                                      hard_break + strlen(hard_break), 42, 20, false, 0);
    assert(!line.wrapped && !strcmp(line.next, "，保留原换行"));
    const char *narrow = "字，";
    line = dictionary_definition_line(narrow, narrow, narrow + strlen(narrow), 42, 3, false, 0);
    assert(line.next > narrow);
}
"""
    with tempfile.TemporaryDirectory(prefix="pico-dictionary-lines-") as directory:
        unit = Path(directory) / "test.c"
        unit.write_text(harness)
        executable = unit.with_suffix("")
        subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined",
                        "-I", str(ROOT / "main/book"), str(unit), "-o", str(executable)], check=True)
        subprocess.run([str(executable)], check=True)
    print("Lookup definitions: word spaces, hyphens, CJK closing punctuation, and hard breaks passed")


def test_download_card_poll():
    source = (ROOT / "main/font/standard_font_install.c").read_text()
    interval = source[source.index("enum { READ_BYTES"):].splitlines()[0]
    checks = source[source.index("static standard_font_state_t transfer_state("):
                    source.index("static bool resource_can_install(")]
    stubs = r"""
#include <assert.h>
#include <stdatomic.h>
#include <stddef.h>
#include "standard_font_install.h"

static int64_t now;
static uint32_t media_epoch = 1;
static unsigned physical_checks;
static bool present = true, replace_during_check;
static atomic_bool s_cancelled;
static int64_t esp_timer_get_time(void) { return now; }
static uint32_t record_store_media_epoch(void) { return media_epoch; }
static bool card_ready(void) {
    ++physical_checks;
    if (replace_during_check) ++media_epoch;
    return present;
}
"""
    tests = r"""
int main(void) {
    int64_t next = 0;
    assert(check_card(1, &next) == STANDARD_FONT_DOWNLOADING && physical_checks == 1);
    now = next - 1;
    for (int i = 0; i < 200; ++i)
        assert(check_card(1, &next) == STANDARD_FONT_DOWNLOADING);
    assert(physical_checks == 1);

    atomic_store(&s_cancelled, true);
    assert(check_card(1, &next) == STANDARD_FONT_CANCELLED && physical_checks == 1);
    atomic_store(&s_cancelled, false);
    ++media_epoch;
    assert(check_card(1, &next) == STANDARD_FONT_MEDIA_ERROR && physical_checks == 1);
    --media_epoch;

    // 模拟网络读阻塞超过间隔，写入前立即发现拔卡。
    now = next + 1;
    present = false;
    assert(check_card(1, &next) == STANDARD_FONT_MEDIA_ERROR && physical_checks == 2);
    present = true;
    assert(check_card(1, &next) == STANDARD_FONT_DOWNLOADING && physical_checks == 3);

    // 提交边界强制检测，即使上次检测刚完成。
    present = false;
    assert(check_card(1, NULL) == STANDARD_FONT_MEDIA_ERROR && physical_checks == 4);
    present = true;
    replace_during_check = true;
    assert(check_card(1, NULL) == STANDARD_FONT_MEDIA_ERROR && physical_checks == 5);
}
"""
    with tempfile.TemporaryDirectory(prefix="pico-dictionary-poll-") as tmp:
        source = Path(tmp) / "test.c"
        executable = source.with_suffix("")
        source.write_text(stubs + "\n" + interval + "\n" + checks + tests)
        subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror",
                        "-fsanitize=address,undefined", "-I", str(ROOT / "main/font"),
                        str(source), "-o", str(executable)], check=True)
        subprocess.run([str(executable)], check=True)
    print("Download card polling: paced I2C checks, prompt cancellation, and media changes passed")


def test_download_progress_refresh():
    source = (ROOT / "main/ui/ui_dictionary_catalog.c").read_text()
    directions = source[source.index("static const char *const directions["):
                        source.index("_Static_assert(DICTIONARY_PACKAGE_COUNT")]
    geometry = source[source.index("static int row_height(void)"):
                      source.index("static bool current_default(")]
    detail = source[source.index("static void draw_item_detail("):
                    source.index("static void draw_catalog_body(")]
    update = source[source.index("EpdRect ui_dictionary_catalog_draw_update("):
                    source.index("app_redraw_t ui_dictionary_catalog_back(")]
    tick = source[source.index("static app_redraw_t tick_batch("):
                  source.index("app_redraw_t ui_dictionary_catalog_tick(")]
    stubs = r"""
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "standard_font_install.h"
#define UI_PAGE_Y(y) ((y)-24)
#define UI_NAV_TOP 1136
#define UI_LOCK_WIDTH 684
#define UI_GRAY_WHITE 255
#define UI_GRAY_BLACK 0
#define UI_TEXT_CAPTION 22
#define UI_MSG(text) text
enum { EPD_DRAW_ALIGN_LEFT, EPD_DRAW_ALIGN_RIGHT };

typedef struct { int x,y,width,height; } EpdRect;
typedef enum { APP_REDRAW_NONE,APP_REDRAW_AREA,APP_REDRAW_PAGE } app_redraw_t;
static bool s_running=true,s_cancel;
static unsigned s_selected=(1u<<DICTIONARY_PACKAGE_COUNT)-1;
static unsigned s_batch=(1u<<DICTIONARY_PACKAGE_COUNT)-1;
static int s_active=-1,s_last=-1,s_progress_dirty=-1,s_page;
static standard_font_file_t s_files[DICTIONARY_PACKAGE_COUNT];
static standard_font_status_t s_status[DICTIONARY_PACKAGE_COUNT],next_status;
static unsigned clears,details,bodies,started;
static int item;
static EpdRect cleared,box_drawn,bar;
static int caption_y,caption_px,percent_y,percent_px,percent_right;
static char drawn_percent[8];
static int ui_list_row_height(bool caption) { assert(caption); return 86; }
static int ui_list_visible_rows(int top,int bottom,int height) { return (bottom-top)/height; }
static EpdRect ui_nav_page_arrow_rect(int dir,int center) { return (EpdRect){dir,center-32,96,64}; }
static void epd_fill_rect(EpdRect area,int color,uint8_t *fb) {
    assert(fb);
    if (color==UI_GRAY_WHITE) { cleared=area; ++clears; }
    else if (color==0xd0) bar=area;
}
static const char *ui_message(const char *text) { return text; }
static int ui_text_line_height(int px) { return px+8; }
static int ui_text_effective_px(int px) { return px; }
static int ui_text_fixed_width_px(int px,const char *text) { return px*(int)strlen(text)/2; }
static int ui_text_fit_px(int px,const char *text,int width,int height) {
    assert(text[0] && width>0 && height>0);
    return px;
}
static void ui_text_fixed_vc(uint8_t *fb,int x,int y,int px,const char *text,int align,bool inverse) {
    assert(fb && !inverse);
    if (align==EPD_DRAW_ALIGN_LEFT) {
        assert(x==108);
        caption_y=y; caption_px=px;
    } else {
        percent_y=y; percent_px=px; percent_right=x;
        snprintf(drawn_percent,sizeof(drawn_percent),"%s",text);
    }
}
unsigned dictionary_package_size(dictionary_package_t index) {
    return (index+1u)*1024*1024;
}
void dictionary_package_start(dictionary_package_t index) {
    assert((unsigned)index==started); ++started;
}
standard_font_status_t dictionary_package_status(dictionary_package_t index) {
    assert(s_active==(int)index); return next_status;
}
standard_font_file_t dictionary_package_file(dictionary_package_t index) {
    assert(s_active==(int)index); return STANDARD_FONT_PRESENT;
}
static void app_settings_dismiss_dictionary_prompt(void) {}
static void update_defaults(void) {}
"""
    paint_hooks = r"""
#undef draw_item_detail
static void draw_catalog_body(uint8_t *fb) { assert(fb); ++bodies; }
static void draw_item_detail(uint8_t *fb,EpdRect box,int index) {
    ++details; item=index; box_drawn=box;
    drawn_percent[0]=0;
    paint_item_detail(fb,box,index);
}

static void assert_percent(EpdRect box,const char *expected) {
    assert(!strcmp(drawn_percent,expected));
    if (*expected) {
        assert(percent_y==caption_y && percent_px==caption_px);
        assert(percent_right==bar.x+bar.width);
        assert(bar.y>percent_y && percent_y>box.y+box.height/2);
    }
}
"""
    assertions = r"""
int main(void) {
    uint8_t fb=0;
    paint_item_detail(&fb,item_rect(0),0);
    assert_percent(item_rect(0),"");
    for (unsigned file=0; file<DICTIONARY_PACKAGE_COUNT; ++file) {
        assert(tick_batch()==APP_REDRAW_AREA);
        assert(started==file+1);
        EpdRect row=item_rect((int)file);
        paint_item_detail(&fb,row,file);
        assert_percent(row,"0%");
        EpdRect region=ui_dictionary_catalog_draw_update(&fb);
        assert(region.y==LIST_TOP && region.y+region.height==UI_NAV_TOP);
        assert(bodies==file*2+1);
        for (unsigned pc=0;pc<100;++pc) {
            next_status=(standard_font_status_t){STANDARD_FONT_DOWNLOADING,pc,true};
            app_redraw_t redraw=tick_batch();
            if (!pc || pc%5) {
                assert(redraw==APP_REDRAW_NONE);
                continue;
            }
            assert(redraw==APP_REDRAW_AREA && s_status[file].percent==pc);
            unsigned before=clears;
            region=ui_dictionary_catalog_draw_update(&fb);
            assert(clears==before+1 && item==(int)file && bodies==file*2+1);
            assert(region.x==cleared.x && region.y==cleared.y &&
                   region.width==cleared.width && region.height==cleared.height);
            assert(region.x>box_drawn.x && region.x+region.width<default_rect(box_drawn).x);
            assert(region.y>=box_drawn.y+box_drawn.height/2-2 &&
                   region.y+region.height<box_drawn.y+box_drawn.height);
            char expected[8];
            snprintf(expected,sizeof(expected),"%u%%",pc);
            assert_percent(box_drawn,expected);
        }
        next_status=(standard_font_status_t){STANDARD_FONT_DOWNLOADING,100,true};
        assert(tick_batch()==APP_REDRAW_AREA);
        region=ui_dictionary_catalog_draw_update(&fb);
        assert(region.width>0);
        assert_percent(row,"");
        next_status=(standard_font_status_t){STANDARD_FONT_INSTALLED,100,false};
        assert(tick_batch()==APP_REDRAW_AREA);
        region=ui_dictionary_catalog_draw_update(&fb);
        assert(region.y==LIST_TOP && region.y+region.height==UI_NAV_TOP);
        assert(bodies==file*2+2);
        paint_item_detail(&fb,row,file);
        assert_percent(row,"");
    }
    assert(tick_batch()==APP_REDRAW_NONE && details==20*DICTIONARY_PACKAGE_COUNT);
    s_progress_dirty=0; s_page=1;
    unsigned before=clears;
    assert(ui_dictionary_catalog_draw_update(&fb).width==0 && clears==before);
    assert(pages()>0);
}
"""
    with tempfile.TemporaryDirectory(prefix="pico-dictionary-progress-") as tmp:
        unit = Path(tmp) / "test.c"
        executable = unit.with_suffix("")
        unit.write_text(stubs + directions + geometry + "\n#define draw_item_detail paint_item_detail\n" +
                        detail + paint_hooks + update + tick + assertions)
        subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror",
                        "-fsanitize=address,undefined", "-I", str(ROOT / "main/font"),
                        str(unit), "-o", str(executable)], check=True)
        subprocess.run([str(executable)], check=True)
    print("Dictionary progress refresh: 5% steps, detail-only updates, and bounded stage changes passed")


def check_geometry(opened):
    x, y, width, height, _, _, _, _, sx, sy, sw, sh = opened["dictionary_geometry"][:12]
    assert sw > 0 and sh > 0
    assert x + width <= sx or x >= sx + sw or y + height <= sy or y >= sy + sh
    return x, y


def test_simplified_catalog(catalog):
    data = (catalog / "IF简明中文词典.ifdict").read_bytes()
    assert data[:8] == b"IFDICT2\x00" and data[16:20] == b"zhzh"
    count, total = struct.unpack_from("<II", data, 8)
    assert total == len(data)
    words = {}
    samples = {"怅然", "悵然", "发", "發", "髮", "阅读", "行", "重", "长", "長", "乐", "樂", "和"}
    for i in range(count):
        off, length = struct.unpack_from("<II", data, 20 + i * 8)
        word, definition = data[off:off + length].decode("utf-8").split("\t", 1)
        if word in samples:
            words[word] = definition
    assert words.keys() == samples
    for word in ("怅然", "悵然"):
        assert words[word] == "[chàng rán]\n忧思失意的样子。"
    assert words["阅读"].startswith("[yuè dú]\n")
    assert words["发"].startswith("[fā / fà]\n")
    assert words["發"].startswith("[fā]\n") and words["髮"].startswith("[fà]\n")
    for word in ("发", "發", "髮"):
        assert "放射" in words[word] and "人类头上的毛" in words[word]
    readings = {
        "行": {"háng", "héng", "xíng"}, "重": {"chóng", "zhòng"},
        "长": {"cháng", "zhǎng"}, "長": {"cháng", "zhǎng"},
        "乐": {"lè", "yuè", "lào"}, "樂": {"lè", "yuè", "lào"},
        "和": {"hé", "hè", "hú", "huó", "huò"},
    }
    for word, expected in readings.items():
        first = words[word].splitlines()[0]
        assert first.startswith("[") and first.endswith("]")
        entries = first[1:-1].split(" / ")
        assert len(entries) == len(expected) and set(entries) == expected, (word, entries)
    assert data[-12:-4] == b"IFATTR1\x00"
    size, = struct.unpack_from("<I", data, len(data) - 4)
    notice = data[-12 - size:-12].decode("utf-8")
    assert all(name in notice for name in ("Chinese Wiktionary", "Kaikki", "Wiktextract", "LinguPengu",
                                          "CC-CEDICT", "OpenCC", "Attribution-ShareAlike 4.0"))
    print("Generated dictionary: simplified definitions, traditional aliases, collision senses, pinyin and attribution passed")


def test_simulator(catalog, keyboard=None, download_catalog=None):
    download_catalog = download_catalog or catalog
    with tempfile.TemporaryDirectory(prefix="dictionary-sim-", dir=ROOT / "build") as directory:
        work = Path(directory)
        card = work / "card"
        (work / "build/simulator").mkdir(parents=True)
        (work / "titles.txt").touch()
        for name in ("books", "fonts", "markdown", "dictionaries"):
            (card / name).mkdir(parents=True)
        (card / "books/english.txt").write_text(("Reading is useful. " * 30 + "\n") * 3)
        (card / "books/chinese.txt").write_text(("阅读是有益的。" * 30 + "\n") * 3)
        with ZipFile(card / "books/dictionary.epub", "w") as epub:
            epub.writestr("META-INF/container.xml",
                          '<container><rootfiles><rootfile full-path="book.opf"/></rootfiles></container>')
            epub.writestr("book.opf", '<package><metadata><title>Lookup</title></metadata><manifest>'
                          '<item id="text" href="text.xhtml" media-type="application/xhtml+xml"/>'
                          '</manifest><spine><itemref idref="text"/></spine></package>')
            epub.writestr("text.xhtml", "<html><body><p>" + "Reading is useful. " * 31 + "</p></body></html>")
        dictionaries = card / "dictionaries"
        target = dictionaries / "ECDICT.ifdict"
        chinese_target = dictionaries / "CC-CEDICT.ifdict"
        env = dict(os.environ, PICO_SIM_CARD_ROOT=str(card), PICO_SIM_FRESH_FONT_SETUP="1")
        stems = ("ECDICT", "CC-CEDICT", "IF简明中文词典", "Princeton WordNet 3.0")
        for stem in stems:
            asset = download_catalog / f"{stem}.ifdict"
            fixture = work / asset.name
            shutil.copyfile(asset, fixture)
            env["PICO_SIM_DICTIONARY_" + re.sub(r"[^A-Z0-9]+", "_", stem.upper()).rstrip("_")] = fixture.name

        def render(view="baseline-home", path="", event="", *, panel=0, **faults):
            args = [str(ROOT / "build/simulator/render"), view, path, "0", "48",
                    "build/simulator/frame.bin", "titles.txt", str(panel), "0", "builtin", event, ""]
            run = subprocess.run(args, cwd=work, env={**env, **faults}, capture_output=True,
                                 text=True, timeout=30, check=True)
            return json.loads(run.stdout)

        def tap(x, y):
            return f"t,{x},{y},{x},{y}"

        assert render()["standard_font_setup"][0] == 1
        assert render(event=tap(170, 1080))["standard_font_setup"][0] == 0
        assert render()["dictionary_setup"] == [1, 0]
        action = tap(515, 1080)
        first_boot = render(event=action)
        assert first_boot["route"] == 3 and first_boot["dictionary_setup"] == [0, 1]
        assert render()["dictionary_setup"] == [0, 0]
        connected = dict(PICO_SIM_STANDARD_FONT_WIFI="1")
        saved = dict(PICO_SIM_DOWNLOAD_SAVED_WIFI="available")
        unavailable = dict(PICO_SIM_DOWNLOAD_SAVED_WIFI="unavailable")
        wifi_button, cancel_button = tap(510,1080), tap(170,1080)
        tick = "n,1,0,0,0"
        timeout = "n,33000,0,0,0"
        if keyboard:
            input_dir = card / "system/ime"
            input_pack = input_dir / "pinyin.ifdict"
            backup = input_dir / ".pinyin.before"
            partial = input_dir / ".input.part"
            press = tap(342,1032)
            keyboard_fixture = work / "keyboard-source.bin"
            shutil.copyfile(keyboard,keyboard_fixture)
            pack = keyboard_fixture.read_bytes()
            count, notice_size = struct.unpack_from("<II",pack,8)
            assert pack[:8] == b"IFPY002\0"
            notice_at = 16 + count*64
            notice = pack[notice_at:]
            assert len(notice) == notice_size
            if notice.startswith(b"Version: "):
                notice = notice.split(b"\n",1)[1]

            def versioned_fixture(version):
                new_notice = f"Version: {version}\n".encode() + notice
                return pack[:12] + struct.pack("<I",len(new_notice)) + pack[16:notice_at] + new_notice

            def manifest(version, data):
                return json.dumps({"version":version,"bytes":len(data),"sha256":hashlib.sha256(data).hexdigest()})

            keyboard_data = versioned_fixture("1.0")
            keyboard_fixture.write_bytes(keyboard_data)
            version_fixture = work / "keyboard-versions.json"
            version_fixture.write_text(manifest("1.0",keyboard_data))
            fixture = dict(PICO_SIM_INPUT_DICTIONARY_SOURCE=keyboard_fixture.name,
                           PICO_SIM_INPUT_DICTIONARY_MANIFEST=version_fixture.name)
            checked = f"{tick};{tick}"
            update = f"{checked};{press}"
            root_page = render("settings-0")["settings_geometry"]
            entry = tap(510,root_page[1]) + ";" + tap(200,root_page[0]+3*root_page[4]//2)
            assert render("settings-0",event=entry)["settings_page"] == 35
            assert render("settings-35",event=tap(56,108))["settings_page"] == 0
            assert render("settings-35",event="k,1,0,0,0")["settings_page"] == 0
            assert render("settings-35")["input_suggestions"] == [1,1]
            assert render("settings-35",event=tap(520,226))["input_suggestions"] == [0,1]
            assert render("settings-35",event=tap(520,314),PICO_TEST_NVS_SET_FAIL="ime_options")["input_suggestions"] == [0,1]
            assert render("settings-35",event=tap(520,314))["input_suggestions"] == [0,0]
            assert render("settings-35")["input_suggestions"] == [0,0]
            assert render("settings-35",event=tap(520,226)+";"+tap(520,314))["input_suggestions"] == [1,1]
            assert render("settings-35")["input_dictionary_labels"] == ["尚未安装","联网后检查","下载词库"]
            assert render("settings-35",event=checked,**fixture,**connected)["input_dictionary_labels"] == ["尚未安装","1.0","下载词库"]
            assert render("settings-35",event=press,**fixture)["route"] == -1 and not input_pack.exists()
            assert render("settings-35",event=f"{press};{cancel_button}",**fixture)["route"] == -1
            assert render("settings-35",event=f"{press};{wifi_button}",**fixture)["route"] == 5
            assert render("settings-35",event=f"{press};{wifi_button}",**fixture,**unavailable)["route"] == -1
            assert render("settings-35",event=f"{press};{timeout};{wifi_button}",**fixture,**unavailable)["route"] == 5
            render("settings-35",event=press,**fixture,**connected,PICO_SIM_CARD_ABSENT="1")
            assert not input_pack.exists()
            render("settings-35",event=press,**fixture,**connected,PICO_SIM_CANCEL_FONT_DOWNLOAD="1")
            assert not input_pack.exists() and not partial.exists()
            bad = work / "bad-input.bin"
            bad.write_bytes(bytes(len(keyboard_data)))
            bad_fixture = {**fixture,"PICO_SIM_INPUT_DICTIONARY_SOURCE":bad.name}
            render("settings-35",event=press,**bad_fixture,**connected)
            assert not input_pack.exists() and not partial.exists()
            input_pack.write_bytes(b"preserve existing file")
            render("settings-35",event=press,**fixture,**connected)
            assert input_pack.read_bytes() == b"preserve existing file"
            input_pack.unlink()
            install = render("settings-35",event=f"{press};{tick};{tick}",**fixture,**saved)
            assert install["route"] == -1 and install["settings_page"] == 35
            assert input_pack.read_bytes() == keyboard_data and not partial.exists()
            input_pack.unlink()
            install = render("settings-35",event=f"{press};{wifi_button};{tick}",**fixture,
                             PICO_SIM_STANDARD_FONT_WIFI_ROUNDTRIP="1")
            assert install["route"] == -1 and install["settings_page"] == 35
            assert input_pack.read_bytes() == keyboard_data
            latest = render("settings-35",event=update,**bad_fixture,**connected)
            assert latest["input_dictionary_labels"] == ["1.0","1.0","已是最新版本"]
            assert input_pack.read_bytes() == keyboard_data
            legacy = (ROOT/"assets/ime/pinyin.ifdict").read_bytes()
            input_pack.write_bytes(legacy)
            earlier = render("settings-35",event=checked,**fixture,**connected)
            assert earlier["input_dictionary_labels"] == ["早期版本","1.0","更新词库"]
            render("settings-35",event=update,**fixture,**connected,PICO_SIM_CANCEL_FONT_DOWNLOAD="1")
            assert input_pack.read_bytes()==legacy and not backup.exists() and not partial.exists()
            render("settings-35",event=update,**bad_fixture,**connected)
            assert input_pack.read_bytes()==legacy and not backup.exists()
            fat = dict(PICO_TEST_FATFS_RENAME="1")
            render("settings-35",event=update,**fixture,**connected,**fat)
            assert input_pack.read_bytes()==keyboard_data and not backup.exists()
            previous = versioned_fixture("0.9")
            input_pack.write_bytes(previous)
            render("settings-35",event=update,**fixture,**connected,**fat,
                   PICO_TEST_RENAME_FAIL_TO="/sdcard/system/ime/pinyin.ifdict")
            assert backup.read_bytes()==previous and not input_pack.exists() and not partial.exists()
            render("settings-35",event=update,**fixture,**connected,**fat)
            assert input_pack.read_bytes()==keyboard_data
            newer_data = versioned_fixture("1.10")
            version_fixture.write_text(manifest("1.10",newer_data))
            keyboard_fixture.write_bytes(newer_data)
            newer = render("settings-35",event=checked,**fixture,**connected)
            assert newer["input_dictionary_labels"] == ["1.0","1.10","更新词库"]
            render("settings-35",event=update,**fixture,**connected)
            assert input_pack.read_bytes()==newer_data
            version_fixture.write_text(manifest("1.0",keyboard_data))
            keyboard_fixture.write_bytes(keyboard_data)
            downgrade = render("settings-35",event=update,**fixture,**connected)
            assert downgrade["input_dictionary_labels"] == ["1.10","1.0","已是最新版本"]
            assert input_pack.read_bytes()==newer_data
            version_fixture.write_text(manifest("2.0",newer_data))
            keyboard_fixture.write_bytes(newer_data)
            render("settings-35",event=update,**fixture,**connected)
            assert input_pack.read_bytes()==newer_data
            version_fixture.write_text('{"version":"2..0","bytes":9785267,"sha256":"'+"0"*64+'"}')
            bad_version = render("settings-35",event=update,**fixture,**connected)
            assert bad_version["input_dictionary_labels"] == ["1.10","待确认","检查更新"]
            assert sorted(p.name for p in input_dir.iterdir())==["pinyin.ifdict"]
            print("Keyboard installer: compared live versions, verified updates, and preserved the installed pack across downgrade, invalid manifests, cancellation, and FAT failures")
        shutil.copyfile(catalog / target.name,target)
        shutil.copyfile(catalog / chinese_target.name,chinese_target)

        english = "/sdcard/books/english.txt"
        long_press = "l,150,200,150,200"
        baseline = render("book-1", english)
        frame = work / "build/simulator/frame.bin"
        baseline_pixels = frame.read_bytes()
        opened = render("book-1", english, long_press)
        assert opened["dictionary_label"] == "ECDICT 英汉词典"
        assert check_geometry(opened)[1] > 684
        opened_pixels = frame.read_bytes()
        _, card_top, _, _, start_x, start_y, end_x, end_y, sx, sy, sw, sh = opened["dictionary_geometry"][:12]
        def pixel(buffer, x, y):
            return (buffer[y * 342 + x//2] >> (4*(x % 2))) & 15
        def check_shadow(state, reverse=None):
            x, y, w, h = state["dictionary_geometry"][:4]
            pixels = frame.read_bytes()
            def shade(sx, sy):
                if reverse is None:
                    return pixel(pixels,sx,sy)
                px, py = (sy,1215-sx) if reverse else (683-sy,sx)
                return pixel(pixels,px,py)
            if w < (684 if reverse is None else 1216):
                strip = [shade(x-d if x else w-1+d,y+h//2) for d in (1,7)]
            else:
                strip = [shade(w//2,y-d if y else h-1+d) for d in (1,7)]
            assert strip == [9,15], (state["dictionary_geometry"], reverse, strip)
        check_shadow(opened)
        assert all(pixel(opened_pixels, x, y) == 15 - pixel(baseline_pixels, x, y)
                   for x in range(sx + 3, sx + sw - 3) for y in range(sy, sy + sh - 16))
        assert start_y == end_y == card_top+28 and start_x < end_x
        for y in range(sy, sy + sh - 16):
            for x in range(sx+sw+36, 614):
                original = pixel(baseline_pixels,x,y)
                assert pixel(opened_pixels,x,y) == 9 + (6*original+7)//15
        shortcuts = render("book-1", english, panel=12)
        _, row_height, rows = shortcuts["reader_controls_geometry"]
        hold_row = tap(200,220+row_height*(rows-1)+row_height//2)
        render("book-1", english, hold_row, panel=12)
        assert not render("book-1", english, long_press)["dictionary_open"]
        render("book-1", english, hold_row, panel=12)
        assert render("book-1", english, long_press)["dictionary_open"]
        def adjust(state, side, direction, reverse=None):
            x,y,w,_,left_x,left_y,right_x,right_y = state["dictionary_geometry"][:8]
            button = min(56, (w-60)//4)
            px,py = (left_x+(button if direction>0 else 0),left_y) if side==0 else (
                right_x-(button if direction<0 else 0),right_y)
            if reverse is not None:
                px,py = (py,1215-px) if reverse else (683-py,px)
            return ";" + tap(px,py)
        events = long_press + adjust(opened,1,1)
        expanded = render("book-1", english, events)
        assert expanded["dictionary_open"] and expanded["dictionary_word"] == "reading i"
        assert expanded["reader_offset"] == baseline["reader_offset"]
        check_geometry(expanded)
        restored = render("book-1", english, events + adjust(expanded,1,-1))
        assert restored["dictionary_word"] == "reading"
        inward = render("book-1", english, long_press + adjust(opened,0,1))
        assert inward["dictionary_word"] == "eading"
        assert render("book-1", english, long_press + adjust(opened,0,1)
                      + adjust(inward,0,-1))["dictionary_word"] == "reading"
        below = render("book-1", english, "l,150,811,150,811")
        assert below["dictionary_open"] and check_geometry(below)[1] == 0
        check_shadow(below)
        for language, word, expect in (("english", "reading", "阅读"), ("chinese", "阅读", "to read")):
            card_open = render("book-1", f"/sdcard/books/{language}.txt", long_press)
            assert card_open["dictionary_open"] and card_open["dictionary_word"] == word
            assert card_open["dictionary_result"] == 0 and expect in card_open["dictionary_definition"]
        epub = render("book-1", "/sdcard/books/dictionary.epub", long_press)
        assert epub["dictionary_open"] and epub["dictionary_word"] == "reading"
        (card / "markdown/styled.md").write_text("# **阅读**指南\n\n**阅读**是有益的。\n\n**Read**ing is useful.\n")
        (card / "markdown/table.md").write_text("| 阅读 | 纸张 |\n| :--- | ---: |\n| reading | page |\n")
        for name, x, y, expected in (("styled",60,180,"阅读"), ("styled",112,400,"reading"),
                                      ("table",60,180,"阅读"), ("table",60,240,"reading")):
            path = f"/sdcard/markdown/{name}.md"
            native_offset = render("book-1",path)["reader_offset"]
            event = f"l,{x},{y},{x},{y}"
            note = render("book-1",path,event)
            assert note["dictionary_open"] and note["dictionary_word"] == expected and note["dictionary_result"] == 0
            check_geometry(note)
            check_shadow(note)
            assert note["reader_offset"] == native_offset
            closed = render("book-1",path,event + ";" + tap(x,y))
            assert not closed["dictionary_open"] and closed["reader_offset"] == native_offset
        print("Markdown lookup: styled heading, mixed styled word, table heading and cell all passed")
        screen = work / "build/simulator/nvs/read_pico/book_screen"
        for layout in (1, 2):
            screen.write_bytes(bytes([layout]))
            for reversed_screen, x, y in ((False, 595, 150), (True, 88, 1065)):
                opened = render("book-1", english, f"l,{x},{y},{x},{y}",
                                **({"PICO_SIM_READER_REVERSE": "1"} if reversed_screen else {}))
                assert opened["dictionary_open"] and opened["dictionary_word"] == "reading"
                assert check_geometry(opened)[0] > 610
                assert opened["dictionary_geometry"][1:4:2] == [0,684]
                check_shadow(opened,reversed_screen)
                shrink = render("book-1", english, f"l,{x},{y},{x},{y}" + adjust(opened,0,1,reversed_screen),
                                **({"PICO_SIM_READER_REVERSE": "1"} if reversed_screen else {}))
                assert shrink["dictionary_open"] and shrink["dictionary_word"] == "eading"
                right_x = 970
                right_y = 88
                rx, ry = (right_y, 1215-right_x) if reversed_screen else (683-right_y, right_x)
                opposite = render("book-1", english, f"l,{rx},{ry},{rx},{ry}",
                                  **({"PICO_SIM_READER_REVERSE": "1"} if reversed_screen else {}))
                assert opposite["dictionary_open"], (layout, reversed_screen)
                assert check_geometry(opposite)[0] == 0
                assert opposite["dictionary_geometry"][1:4:2] == [0,684]
                check_shadow(opposite,reversed_screen)
        screen.unlink()
        other = target.parent / "Z-Test.ifdict"
        other.write_bytes(compile_dictionary([("reading", "custom definition")],source_language="en",target_language="zh"))
        def card_press(opened, x_offset, y_offset, *, right=False, bottom=False):
            x,y,w,h = opened["dictionary_geometry"][:4]
            return ";" + tap(x+(w if right else 0)+x_offset,y+(h if bottom else 0)+y_offset)

        def switch_dictionary(opened):
            return card_press(opened,-104,85,right=True)

        opened = render("book-1", english, long_press)
        changed = render("book-1", english, long_press + switch_dictionary(opened))
        assert changed["dictionary_open"] and changed["dictionary_definition"] == "custom definition"
        assert changed["dictionary_label"] == "Z-Test"
        assert changed["dictionary_geometry"][3] < 220 and changed["dictionary_geometry"][13] == 1
        landscape_press = "l,595,150,595,150"
        def landscape_lookup():
            screen.write_bytes(bytes([1]))
            try:
                opened = render("book-1",english,landscape_press)
                x, y, width, _ = opened["dictionary_geometry"][:4]
                switch = tap(683-(y+85),x+width-104)
                result = render("book-1",english,landscape_press+";"+switch)
                check_geometry(result)
                assert result["dictionary_geometry"][1:4:2] == [0,684]
                return result
            finally:
                screen.unlink()

        wide_short = landscape_lookup()
        assert wide_short["dictionary_definition"] == "custom definition"
        assert wide_short["dictionary_geometry"][13] == 1
        phrase = "An extended definition with examples, related terms, and usage notes."
        other.write_bytes(compile_dictionary([("reading", "[ˈriːdɪŋ]\n" + "\n".join([phrase]*10))],source_language="en",target_language="zh"))
        wide_long = landscape_lookup()
        assert wide_long["dictionary_definition"].startswith(phrase)
        assert wide_long["dictionary_geometry"][13] > 1
        switch = switch_dictionary(opened)
        lengthy = render("book-1", english, long_press + switch)
        assert lengthy["dictionary_pronunciation"] == "[ˈriːdɪŋ]"
        assert lengthy["dictionary_definition"].startswith(phrase)
        assert lengthy["dictionary_geometry"][3] > changed["dictionary_geometry"][3]
        assert lengthy["dictionary_geometry"][12] == 0 and lengthy["dictionary_geometry"][13] > 1
        right = card_press(lengthy,-50,-24,right=True,bottom=True)
        left = card_press(lengthy,50,-24,bottom=True)
        page2 = render("book-1", english, long_press + switch + right)
        assert page2["dictionary_geometry"][12] == 1
        back = render("book-1", english, long_press + switch + right + left)
        assert back["dictionary_geometry"][12] == 0
        closed = render("book-1", english, long_press + ";k,1,0,0,0")
        assert not closed["dictionary_open"] and closed["reader_offset"] == baseline["reader_offset"]
        other.unlink()
        target.unlink()
        chinese_target.unlink()
        missing = render("book-1", english, long_press)
        assert missing["dictionary_open"] and missing["dictionary_result"] == 1
        top, tab, _, _, step = render("settings-0")["settings_geometry"][:5]
        entry = render("settings-0", event=tap(510,tab)+";"+tap(260,top+2*step+step//2))
        assert entry["dictionary_setup"][:2] == [0, 1]
        catalog_page = render("settings-34")
        assert catalog_page["dictionary_setup"][:2] == [0, 1]
        assert catalog_page["settings_geometry"][14:] == [1,0]
        installed, selected, count, y, step, rows, button, _, defaults = entry["dictionary_catalog"][:9]
        assert (installed, selected, count, defaults) == (0, 0, 4, 0) and rows >= count
        checks = [tap(130, y + step*i + step//2) for i in range(count)]
        defaults = [tap(577, y + step*i + step//2) for i in range(count)]
        untouched = render("settings-34", event=defaults[-1], **connected)
        assert untouched["dictionary_catalog"][:2] == [0, 0]
        assert untouched["dictionary_catalog"][8] == 0
        all_checked = render("settings-34", event=";".join(checks), **connected)
        assert all_checked["dictionary_catalog"][:2] == [0, 15]
        events = ";".join(checks + [tap(342, button)])
        start = ";".join([checks[0],tap(342,button)])
        assert render("settings-34",event=start)["route"] == -1
        close_wifi = render("settings-34",event=f"{start};{cancel_button}")
        assert close_wifi["route"] == -1 and close_wifi["dictionary_catalog"][:2] == [0,1]
        assert render("settings-34",event=f"{start};{wifi_button}")["route"] == 5
        assert render("settings-34",event=f"{start};{wifi_button}",**unavailable)["route"] == -1
        assert render("settings-34",event=f"{start};{timeout};{wifi_button}",**unavailable)["route"] == 5
        auto = render("settings-34",event=";".join([start,tick,tick,tick]),**saved)
        assert auto["route"] == -1 and auto["dictionary_catalog"][:2] == [1,0] and target.exists()
        target.unlink()
        auto = render("settings-34",event=";".join([start,wifi_button,tick,tick]),
                      PICO_SIM_STANDARD_FONT_WIFI_ROUNDTRIP="1")
        assert auto["route"] == -1 and auto["dictionary_catalog"][:2] == [1,0] and target.exists()
        target.unlink()
        first_download = ";".join([checks[0],tap(342, button),"n,1,0,0,0","n,1,0,0,0"])
        cancelled = render("settings-34",event=first_download,PICO_SIM_CANCEL_FONT_DOWNLOAD="1",**connected)
        assert cancelled["dictionary_catalog"][7] == 3 and not target.exists()
        fixture = work / target.name
        original = fixture.read_bytes()
        fixture.write_bytes(bytes(len(original)))
        rejected = render("settings-34",event=first_download,**connected)
        assert rejected["dictionary_catalog"][7] == 6 and not target.exists()
        assert not (dictionaries / ".standard-dictionary.part").exists()
        fixture.write_bytes(original)
        half = render("settings-34", event=events + ";" + ";".join(["n,1,0,0,0"]*2), **connected)
        assert half["dictionary_catalog"][9:] == [15,100,0,0,0]
        for stem in stems[:2]:
            (card / "dictionaries" / (stem + ".ifdict")).unlink()
        checked = render("settings-34", event=events + ";" + ";".join(["n,1,0,0,0"]*10), **connected)
        assert checked["dictionary_catalog"][9:] == [15,100,100,100,100], checked["dictionary_catalog"]
        assert checked["dictionary_catalog"][:2] == [15, 0], checked["dictionary_catalog"]
        for stem in stems:
            name = f"{stem}.ifdict"
            assert (card / "dictionaries" / name).read_bytes() == (download_catalog / name).read_bytes()
        disabled = render("settings-34", event=checks[0], **connected)
        assert disabled["dictionary_catalog"][:2] == [15, 0]
        assert disabled["dictionary_catalog"][8] == 3

        def lookup(path, extra=""):
            return render("book-1", f"/sdcard/books/{path}.txt", long_press + extra)["dictionary_definition"]

        assert "阅读" in lookup("english")
        assert "to read" in lookup("chinese")
        failed = render("settings-34", event=defaults[3], PICO_TEST_NVS_SET_FAIL="dict_en")
        assert failed["dictionary_catalog"][8] == 3
        only_english = render("settings-34", event=defaults[3], **connected)
        assert only_english["dictionary_catalog"][8] == 10
        assert "written" in lookup("english")
        assert "to read" in lookup("chinese")
        both = render("settings-34", event=defaults[2], **connected)
        assert both["dictionary_catalog"][8] == 12
        assert render("settings-34")["dictionary_catalog"][8] == 12
        shutil.copyfile(catalog / "IF简明中文词典.ifdict", dictionaries / "IF简明中文词典.ifdict")
        assert render("settings-34")["dictionary_catalog"][:2] == [15, 0]
        (card / "books/polyphonic.txt").write_text(("重 " * 30 + "\n") * 6)
        samples = (render("book-1","/sdcard/books/polyphonic.txt",f"l,{x},200,{x},200")
                   for x in range(78,300,24))
        readings = next((frame for frame in samples if frame["dictionary_word"] == "重"), None)
        assert readings is not None
        assert readings["dictionary_label"] == "IF简明中文词典"
        assert readings["dictionary_pronunciation"] == "[chóng / zhòng]"
        mono = render("book-1",english,long_press)
        assert mono["dictionary_name"] == "Princeton WordNet 3.0.ifdict"
        assert mono["dictionary_label"] == "普林斯顿英语词网 3.0"
        assert mono["dictionary_target"] == "ECDICT.ifdict"
        english_switched = render("book-1",english,long_press + switch_dictionary(mono))
        assert english_switched["dictionary_label"] == "ECDICT 英汉词典"
        assert "阅读" in english_switched["dictionary_definition"]
        zh = render("book-1","/sdcard/books/chinese.txt",long_press)
        assert zh["dictionary_name"] == "IF简明中文词典.ifdict"
        assert zh["dictionary_label"] == "IF简明中文词典"
        assert zh["dictionary_target"] == "CC-CEDICT.ifdict"
        chinese_switched = render("book-1","/sdcard/books/chinese.txt",long_press + switch_dictionary(zh))
        assert chinese_switched["dictionary_label"] == "CC-CEDICT 汉英词典"
        assert "to read" in chinese_switched["dictionary_definition"]
        assert "written" in lookup("english")
        assert "to read" not in lookup("chinese")
        (card / "dictionaries/Princeton WordNet 3.0.ifdict").unlink()
        assert render("settings-34")["dictionary_catalog"][8] == 5
        assert "阅读" in lookup("english")
        shutil.copyfile(catalog / "Princeton WordNet 3.0.ifdict", card / "dictionaries/Princeton WordNet 3.0.ifdict")
        assert "written" in lookup("english")
        restored_bilingual = render("settings-34", event=";".join(defaults[:2]), **connected)
        assert restored_bilingual["dictionary_catalog"][8] == 3
        assert "阅读" in lookup("english") and "to read" in lookup("chinese")
    print("Simulator: first boot, WiFi return, checked install, cancellation, lookup, switch, close and re-entry passed")


def test_standalone_dictionary():
    with tempfile.TemporaryDirectory(prefix="standalone-dictionary-", dir=ROOT/"build") as path:
        work = Path(path)
        card = work/"card"
        for directory in ("dictionaries", "books", "fonts", "markdown", "system/ime"):
            (card/directory).mkdir(parents=True)
        shutil.copyfile(ROOT/"assets/ime/pinyin.ifdict",card/"system/ime/pinyin.ifdict")
        (work/"build/simulator").mkdir(parents=True)
        (work/"titles.txt").touch()
        env = dict(os.environ,PICO_SIM_CARD_ROOT=str(card))

        def render(view, events="", aux=0, **flags):
            args = [str(ROOT/"build/simulator/render"),view,"",str(aux),"48","build/simulator/frame.bin",
                    "titles.txt","0","0","builtin",events,""]
            proc = subprocess.run(args,cwd=work,env={**env,**flags},capture_output=True,text=True,check=True,timeout=30)
            return json.loads(proc.stdout)

        def tap(x,y):
            return f"t,{x},{y},{x},{y}"

        def spell(text):
            keys = "1234567890qwertyuiopasdfghjkl'zxcvbnm,./"
            events = []
            for char in text:
                if char == " ":
                    events.append(tap(310,1152))
                    continue
                row,col = divmod(keys.index(char),10)
                events.append(tap(12+6*col+(col*606//10+(col+1)*606//10)//2,807+84*row))
            return ";".join(events)

        def put(name, rows, source, target):
            (card/"dictionaries"/name).write_bytes(compile_dictionary(rows,source_language=source,
                                                                      target_language=target,phrases=True))

        language, done = tap(65,1152), tap(619,1152)
        right, left, mid = "k,2,0,0,0", "k,0,0,0,0", "k,1,0,0,0"
        work_view = "dictionary-app"
        assert render("files-0",tap(342,548),aux=-1)["route"] == 8
        assert render(work_view,mid)["route"] == 2
        assert render(work_view,done)["dictionary_app"][:2] == [1,0]
        query = ";".join((language,spell("read up"),done))
        missing = render(work_view,query)
        assert missing["dictionary_app"][1] == 2
        assert render(work_view,query+";"+tap(342,540))["dictionary_setup"][1] == 1
        assert render(work_view,query+";"+tap(342,540))["route"] == 3
        assert render(work_view,query,PICO_SIM_CARD_ABSENT="1")["dictionary_app"][1] == 1

        long_definition = "[riːd ʌp]\n" + "\n".join(f"进一步了解第{i}项。" for i in range(32))
        put("Translate.ifdict",[("read up",long_definition)],"en","zh")
        put("Custom.ifdict",[("read up","[riːd ʌp]\nTo study a subject.")],"en","en")
        put("中文.ifdict",[("阅读","[yuè dú]\n阅览，读书。")],"zh","zh")

        initial = render(work_view,query)["dictionary_app"]
        assert initial[0:3] == [0,3,0] and initial[3] > 1
        assert initial[4:8] == ["read up","Translate.ifdict","[riːd ʌp]",long_definition.split("\n",1)[1]]
        assert render(work_view,query+";"+right)["dictionary_app"][2] == 1
        assert render(work_view,query+";"+right+";"+left)["dictionary_app"][2] == 0
        assert render(work_view,query+";"+tap(630,1089))["dictionary_app"][2] == 1
        assert render(work_view,query+";"+mid)["route"] == 2

        switched = render(work_view,query+";"+right+";"+tap(540,272))["dictionary_app"]
        assert switched[:4] == [0,3,0,1] and switched[5] == "Custom.ifdict"
        assert "study a subject" in switched[7]
        stored = render(work_view,query+";"+tap(300,185))["dictionary_app"]
        assert stored[0] == 1 and stored[8] == "read up"
        assert render(work_view,query+";"+tap(300,185)+";"+mid)["dictionary_app"][:4] == initial[:4]
        assert render(work_view,query+";b,0,0,0,0")["dictionary_app"][1] == 1
        assert render(work_view,query+";b,0,0,0,0;e,0,0,0,0")["dictionary_app"][:4] == initial[:4]

        uppercase = ";".join((language,tap(419,400),spell("read up"),done))
        assert render(work_view,uppercase)["dictionary_app"][4] == "read up"
        miss = ";".join((language,spell("unlisted"),done))
        assert render(work_view,miss)["dictionary_app"][1] == 4
        chinese = ";".join((spell("yuedu"),tap(120,718),done))
        result = render(work_view,chinese)["dictionary_app"]
        assert result[4:8] == ["阅读","中文.ifdict","[yuè dú]","阅览，读书。"]
    print("Standalone dictionary: app tile, input, exact match, case, source, pagination, custom dictionary, return, media and installation handoff passed")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--catalog-directory", type=Path)
    parser.add_argument("--standalone", action="store_true", help="exercise the independent dictionary app via the simulator")
    parser.add_argument("--keyboard-dictionary", type=Path)
    parser.add_argument("--download-catalog-directory", type=Path,
                        help="pinned download fixtures when testing a newer manually installed dictionary")
    args = parser.parse_args()
    test_index()
    test_definition_wrapping()
    test_download_card_poll()
    test_download_progress_refresh()
    if args.standalone:
        test_standalone_dictionary()
    if args.catalog_directory:
        catalog = args.catalog_directory.resolve()
        test_simplified_catalog(catalog)
        test_simulator(catalog, args.keyboard_dictionary.resolve() if args.keyboard_dictionary else None,
                       args.download_catalog_directory.resolve() if args.download_catalog_directory else None)
