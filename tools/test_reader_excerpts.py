#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exercise native selection, Markdown persistence and the independent app over a virtual TF card."""
import json
import os
from pathlib import Path
import subprocess
import tempfile
from zipfile import ZipFile

CLOSED, PREVIEW, LIST, DETAIL, ACTIONS = range(5)

ROOT = Path(__file__).resolve().parents[1]
BINARY = ROOT / "build/simulator/render"
SOURCE = "/sdcard/books/Example.txt"
SENTENCE = "这是第一句，包含数字 3.14 和标点。"


def tap(x, y):
    return f"t,{x},{y},{x},{y}"


def hold(x, y):
    return f"l,{x},{y},{x},{y}"



with tempfile.TemporaryDirectory(dir=ROOT / "build", prefix="reader-excerpts-") as temp:
    work = Path(temp)
    card = work / "card"
    out = work / "build/simulator"
    (out / "nvs/read_pico").mkdir(parents=True)
    (card / "books").mkdir(parents=True)
    (card / "markdown").mkdir()
    book = card / "books/Example.txt"
    book.write_text(SENTENCE + "接着又写了一句。\n\n" + "这是一行用于翻页的文字。\n" * 100)
    (card / "markdown/Example.md").write_text("独立的文档正文。  \n接着还有一句。\n\n下一个段落。\n")
    (out / "titles.txt").touch()
    env = {**os.environ, "PICO_SIM_CARD_ROOT": str(card), "PICO_TEST_FATFS_RENAME": "1"}

    def frame(events="", *, path=SOURCE, view="book-1", panel=1, page=0, **fault):
        args = [str(BINARY), view, path, str(page), "48", str(out / "frame.bin"),
                str(out / "titles.txt"), str(panel), "0", "builtin", events, ""]
        run = subprocess.run(args, cwd=work, env={**env, **fault}, capture_output=True, text=True, timeout=30)
        assert run.returncode == 0, run.stderr[-2000:]
        return json.loads(run.stdout)

    image = out / "frame.bin"
    nvs = out / "nvs/read_pico"

    def body_pixels(**options):
        frame(panel=0,**options)
        return image.read_bytes()[342*170:342*1080]

    def darker_mark(before, after):
        hits = set()
        for i, (old, new) in enumerate(zip(before,after)):
            if old == new:
                continue
            for shift in (0,4):
                if (new >> shift)&15 == 2 and (old >> shift)&15 > 2:
                    hits.add((i%342*2+shift//4,i//342))
        return hits

    base = frame()
    y, height = base["reader_progress_geometry"][1:]
    enter = tap(598, y + height // 2)
    listing = frame(enter)
    assert listing["excerpt_panel"] == LIST and not listing["excerpt_text"]
    assert frame(enter+";"+tap(*listing["excerpt_controls"][2]))["excerpt_panel"] == LIST
    lookup = hold(110,208)
    from_lookup = frame(lookup,panel=0)
    assert from_lookup["dictionary_open"] and from_lookup["dictionary_excerpt_label"] == "摘录整句"
    disabled = (3,6,7,10)
    for arrow in disabled:
        assert not from_lookup["excerpt_arrows_enabled"][arrow-3]
        unchanged = frame(lookup+";"+tap(*from_lookup["excerpt_controls"][arrow]),panel=0)
        assert unchanged["dictionary_open"] and unchanged["dictionary_word"] == from_lookup["dictionary_word"]
        assert unchanged["dictionary_geometry"] == from_lookup["dictionary_geometry"]
    select = lookup + ";" + tap(*from_lookup["excerpt_controls"][0])
    selected = frame(select,panel=0)
    assert selected["excerpt_panel"] == PREVIEW and selected["excerpt_text"] == SENTENCE
    whole = select+";"+tap(*selected["excerpt_controls"][2])
    paragraph = frame(whole,panel=0)
    assert paragraph["excerpt_text"] == SENTENCE+"接着又写了一句。"
    for arrow in (3,4,9,10):
        assert not paragraph["excerpt_arrows_enabled"][arrow-3]
        assert frame(whole+";"+tap(*paragraph["excerpt_controls"][arrow]),panel=0)["excerpt_text"] == paragraph["excerpt_text"]
    assert paragraph["excerpt_arrows_enabled"][5-3] and paragraph["excerpt_arrows_enabled"][8-3]
    shorter = select+";"+tap(*selected["excerpt_controls"][8])
    assert frame(shorter,panel=0)["excerpt_text"] == "这是第一句，包含数字 3.14 和标点"
    longer = select+";"+tap(*selected["excerpt_controls"][10])
    assert frame(longer,panel=0)["excerpt_text"] == SENTENCE+"接着又写了一句。"
    save = select + ";" + tap(*selected["excerpt_controls"][1])
    target = card / "excerpts/摘录·Example.md"
    assert not target.exists()
    plain = body_pixels()
    plain_next = body_pixels(page=1)
    (nvs/"bk_rule").write_bytes(b"\x01")
    guided = body_pixels()
    (nvs/"bk_rule_y").write_bytes(b"\x07")
    shifted_guide = body_pixels()
    (nvs/"bk_rule_y").unlink()
    (nvs/"bk_rule").unlink()
    (nvs/"book_vertical").write_bytes(b"\x01")
    vertical_plain = body_pixels()
    (nvs/"book_vertical").unlink()
    frame(save,panel=0,PICO_TEST_FSYNC_FAIL="1")
    assert not target.exists()
    assert frame(save,panel=0)["excerpt_saved"]
    original = target.read_bytes()
    assert SENTENCE.replace(".", "\\.") in original.decode()
    assert any(line.startswith("## ") and line.endswith(" （1）") for line in original.decode().splitlines())
    frame(save,panel=0)
    assert target.read_bytes() == original
    expired=frame(save+";w,1600,0,0,0",panel=0)
    assert expired["excerpt_panel"] == CLOSED and not expired["excerpt_saved"]
    assert darker_mark(plain,image.read_bytes()[342*170:342*1080])
    turned=frame(save+";k,2,0,0,0",panel=0)
    assert turned["excerpt_panel"] == CLOSED and not turned["excerpt_saved"] and turned["reader_page"] == 1

    # Dark dashes overlay the exact guide rows and follow the configured offset.
    rendered = body_pixels()
    marked = darker_mark(plain,rendered)
    assert marked and body_pixels(page=1) == plain_next
    (nvs/"bk_rule").write_bytes(b"\x01")
    guided_mark = darker_mark(guided,body_pixels())
    assert guided_mark
    assert {y for _, y in guided_mark} == {y for _, y in marked}
    for x,y in guided_mark:
        p = guided[y*342+x//2]
        assert (p >> (4*(x%2)))&15 == 5
    (nvs/"bk_rule_y").write_bytes(b"\x07")
    shifted_mark = darker_mark(shifted_guide,body_pixels())
    assert {y for _, y in shifted_mark} == {y+6 for _, y in guided_mark}
    (nvs/"bk_rule_y").unlink()
    (nvs/"bk_rule").unlink()
    (nvs/"book_vertical").write_bytes(b"\x01")
    assert darker_mark(vertical_plain,body_pixels())
    (nvs/"book_vertical").unlink()

    # The same row has a full reading view on tap and a bottom action sheet on hold.
    listing = frame(enter)
    first_row = listing["excerpt_controls"][2]
    open_detail = enter+";"+tap(*first_row)
    detail = frame(open_detail)
    assert detail["excerpt_panel"] == DETAIL and detail["excerpt_text"] == SENTENCE
    assert frame(open_detail+";"+tap(*detail["excerpt_controls"][0]))["excerpt_panel"] == LIST
    confirm_delete = open_detail+";"+tap(*detail["excerpt_controls"][1])
    confirmation = frame(confirm_delete)
    assert confirmation["excerpt_panel"] == DETAIL
    assert confirmation["excerpt_controls"][1] != detail["excerpt_controls"][1]
    assert frame(confirm_delete+";k,1,0,0,0")["excerpt_panel"] == DETAIL
    detail_jump = open_detail+";"+tap(*detail["excerpt_controls"][2])
    detail_source = frame(detail_jump)
    assert detail_source["excerpt_jump"]
    assert frame(detail_jump+";"+tap(*detail_source["excerpt_controls"][0]))["excerpt_panel"] == DETAIL
    sheet = enter+";"+hold(*first_row)
    actions = frame(sheet,page=1)
    assert actions["excerpt_panel"] == ACTIONS

    # A cancelled context jump keeps the reader's original saved progress.
    jump = sheet + ";" + tap(*actions["excerpt_controls"][0])
    reading = frame(jump, page=1)
    assert reading["excerpt_jump"] and reading["reader_page"] == 0
    assert frame(panel=0, page=-1)["reader_page"] == 1
    back = frame(jump + ";" + tap(*reading["excerpt_controls"][0]), page=1)
    assert not back["excerpt_jump"] and back["reader_page"] == 1 and back["excerpt_panel"] == LIST
    assert not frame(jump + ";" + tap(*reading["excerpt_controls"][1]), page=1)["excerpt_jump"]
    assert frame(panel=0, page=-1)["reader_page"] == 0
    source_text = book.read_text()
    book.write_text(source_text.replace("接着又写了一句", "近处的文字已被改过"))
    rejected = frame(jump,page=1)
    assert not rejected["excerpt_jump"] and rejected["excerpt_panel"] == ACTIONS
    edited = body_pixels()
    detached = target.with_suffix(".test-copy")
    target.rename(detached)
    assert body_pixels() == edited
    detached.rename(target)
    book.write_text(source_text)

    record = original[original.index(b"<!-- if-ink-excerpt:1 "):]
    target.write_bytes(original+record*8)
    paged = frame(enter+";"+tap(*listing["excerpt_controls"][1]))
    assert paged["excerpt_first"] == listing["excerpt_rows"] and paged["excerpt_panel"] == LIST
    target.write_bytes(original)

    # The app grid entry and the standalone document list use production callbacks.
    assert frame(tap(114, 810), path="", view="files-0", panel=0, page=-1)["route"] == 10
    catalog = frame(path="", view="book-9", panel=0)
    assert catalog["excerpt_catalog"] and catalog["document_items"][0] == "/sdcard/excerpts/摘录·Example.md"
    open_row = tap(100,catalog["document_row_top"]+catalog["document_row_step"]//2)
    document = frame(open_row, path="", view="book-9", panel=0)
    assert document["book_view"] == 1 and document["book_path"] == "/sdcard/excerpts/摘录·Example.md"
    menu = frame(open_row + ";k,1,0,0,0",path="",view="book-9",panel=0)
    assert menu["book_view"] == 1 and menu["reader_panel"] == 1
    back_list = frame(open_row + ";k,1,0,0,0;K,1,0,0,0",path="",view="book-9",panel=0)
    assert back_list["excerpt_catalog"] and back_list["book_view"] == 8
    assert frame("k,1,0,0,0", path="", view="book-9", panel=0)["route"] == 2
    assert frame(path="", view="book-8", panel=0)["document_items"][0] == "/sdcard/markdown/Example.md"

    # The standalone catalog uses the standard status bar and no progress ring.
    os.utime(target,(0,0))
    frame(path="", view="book-9", panel=0)
    pixels = image.read_bytes()
    assert pixels[:56*342] != b"\xff"*(56*342)
    y = catalog["document_row_top"] + catalog["document_row_step"]//2
    assert all(pixels[py*342+305:py*342+315] == b"\xff"*10 for py in range(y+5,y+12))

    def archive(events=""):
        return frame(events,path="",view="book-9",panel=0)

    # The existing list controls operate on excerpts and preserve the search on return.
    assert archive(tap(538,90))["book_view"] == 6
    other = target.with_name("摘录·Beta.md")
    other.write_bytes(original)
    source_marker = original.splitlines()[0]
    empty = target.with_name("Empty.md")
    empty.write_bytes(source_marker+b"\n\n# Legacy title without entries\n")
    blank_record = target.with_name("Only whitespace.md")
    blank_record.write_bytes(source_marker+b"\n\n<!-- if-ink-excerpt:1 0 0 00000000 -->\n# Empty title\n> \xe3\x80\x80  \n")
    assert archive()["document_count"] == 2 and empty.is_file() and blank_record.is_file()
    os.utime(target,(1704067200,1704067200))
    os.utime(other,(1704153600,1704153600))
    paths = ["/sdcard/excerpts/摘录·Beta.md", "/sdcard/excerpts/摘录·Example.md"]
    assert archive()["document_items"][:2] == paths
    sort = tap(613,90)
    assert archive(sort)["content_sort_open"]
    assert archive(";".join((sort,tap(342,1090),tap(630,902))))["document_items"][:2] == paths[::-1]
    search = ";".join((tap(538,90),tap(311,1055),tap(590,1152)))
    filtered = archive(search)
    assert filtered["document_count"] == 1 and filtered["document_items"][0] == paths[0]
    found_row = tap(100,filtered["document_row_top"]+filtered["document_row_step"]//2)
    assert archive(search+";"+found_row+";K,1,0,0,0")["document_count"] == 1
    assert archive(search+";"+tap(628,159))["document_count"] == 2

    # Pin survives reopening and does not touch the archive's modification date.
    manage = hold(100,y+catalog["document_row_step"])
    sheet_geometry = archive(manage)["content_card_geometry"]
    ax, ay, aw, ah = sheet_geometry[2:6]
    assert (ax, aw) == (24,318)
    pin = tap(ax+aw//2,ay+ah//2)
    remove = tap(ax+aw+aw//2,ay+ah//2)
    before_mtime = target.stat().st_mtime
    assert archive(manage+";"+pin)["document_items"][:2] == paths[::-1]
    assert archive()["document_items"][:2] == paths[::-1] and target.stat().st_mtime == before_mtime
    assert archive(hold(100,y)+";"+pin)["document_items"][:2] == paths

    # Both formats show one numbered section per excerpt. Opening an old file
    # leaves its bytes intact, including the original generated title.
    opened = archive(tap(100,y+catalog["document_row_step"]))
    assert opened["toc_rows"] == 1
    panel = archive(tap(100,y+catalog["document_row_step"])+";"+tap(342,550))
    assert panel["reader_panel"] == 1
    progress_y, progress_h = panel["reader_progress_geometry"][1:]
    press_disabled = tap(598,progress_y+progress_h//2)
    assert archive(tap(100,y+catalog["document_row_step"])+";"+tap(342,550)+";"+press_disabled)["excerpt_panel"] == CLOSED
    lines = original.splitlines()
    old_marker = b" ".join(next(line for line in lines if line.startswith(b"<!-- if-ink-excerpt:1 ")).split()[:5])+b" -->"
    quote_line = next(line for line in lines if line.startswith(b"> "))
    legacy = b"\n".join((lines[0],b"",b"# Legacy book title",b"",old_marker,
                             b"### 2026-12-17 "+ "· 旧版章节".encode(),quote_line,b""))
    example = tap(100,y+catalog["document_row_step"])
    target.write_bytes(legacy)
    assert archive(example)["toc_rows"] == 1 and target.read_bytes() == legacy
    target.write_bytes(original)
    os.utime(target,(1704067200,1704067200))

    # The three excerpt sizes share endpoints and keep their own preferences.
    md_path = "/sdcard/markdown/Example.md"
    excerpt_path = paths[1]
    md_before = frame(path=md_path,panel=2)
    control = archive(example+";k,1,0,0,0;"+tap(342,1160))
    assert control["reader_panel"] == 2
    assert control["markdown_sizes"][0] == md_before["markdown_sizes"][0]
    assert control["markdown_sizes"][2] == control["markdown_sizes"][0]-2
    assert control["markdown_sizes"][3] < control["markdown_sizes"][2]
    body_y, _, heading_y, date_y = control["markdown_slider_y"]
    assert heading_y < date_y < body_y
    font_page = example+";k,1,0,0,0;"+tap(342,1160)
    assert archive(font_page+";"+tap(625,heading_y))["markdown_sizes"][2] == control["markdown_sizes"][2]+1
    assert archive(font_page+";"+tap(625,body_y))["markdown_sizes"][0] == control["markdown_sizes"][0]+1
    assert archive(font_page+";"+tap(625,date_y))["markdown_sizes"][3] == control["markdown_sizes"][3]+1
    saved_sizes = archive(font_page)["markdown_sizes"]
    for slot in (0,2,3):
        assert saved_sizes[slot] == control["markdown_sizes"][slot]+1
    for slot, slider_y in ((0,body_y),(2,heading_y),(3,date_y)):
        assert archive(font_page+";"+tap(100,slider_y))["markdown_sizes"][slot] == 24
        assert archive(font_page+";"+tap(583,slider_y))["markdown_sizes"][slot] == 100
    assert frame(path=md_path,panel=2)["markdown_sizes"] == md_before["markdown_sizes"]
    layout_page = example+";k,1,0,0,0;"+tap(465,1160)
    layout = archive(layout_page)
    step = layout["reader_controls_geometry"][1]
    md_margin = frame(path=md_path,panel=3)["reader_margin"]
    assert archive(layout_page+";"+tap(625,220+step-40))["reader_margin"] == layout["reader_margin"]+1
    assert archive(layout_page)["reader_margin"] == layout["reader_margin"]+1
    assert frame(path=md_path,panel=3)["reader_margin"] == md_margin

    fonts = card/"fonts"
    fonts.mkdir()
    os.link(ROOT/"main/assets/builtin.ttf",fonts/"ExcerptFace.ttf")
    font_picker = font_page+";"+tap(300,208)
    picker = archive(font_picker)
    assert picker["reader_panel"] == 5
    font_step = picker["reader_controls_geometry"][1]
    chosen = archive(font_picker+";"+tap(300,196+font_step//2))
    assert chosen["reader_panel"] == 2 and chosen["font_path"] == "/sdcard/fonts/ExcerptFace.ttf"
    assert frame(path=excerpt_path,panel=0)["font_path"] == chosen["font_path"]
    assert frame(path=md_path,panel=0)["font_path"] == md_before["font_path"]
    assert archive(font_page+";"+tap(574,271))["reader_weight"] == 2
    assert frame(path=excerpt_path,panel=0)["reader_weight"] == 2
    assert frame(path=md_path,panel=0)["reader_weight"] == 0
    assert archive(font_page+";"+tap(438,271))["reader_weight"] == 0

    # Cancel leaves the Markdown intact; confirm only affects the selected archive.
    manage_other = hold(100,y)
    assert archive(manage_other+";"+remove)["document_delete_confirm"] and other.exists()
    assert archive(manage_other+";"+remove+";"+pin)["document_menu"] and other.exists()
    assert archive(manage_other+";"+remove+";"+remove)["document_count"] == 1
    assert not other.exists() and target.read_bytes() == original and book.is_file()

    # FAT-style rename recovery after interruption and confirmed deletion.
    backup = target.with_suffix(".md.if-excerpt-old")
    target.rename(backup)
    recovered = frame(path="", view="book-9", panel=0)
    assert recovered["excerpt_catalog"] and target.read_bytes() == original

    # A failed replacement may leave the backup as the only committed file.
    next_lookup = hold(110,262)
    next_word = frame(next_lookup,panel=0)
    assert next_word["dictionary_excerpt_label"] == "摘录整句"
    next_selection = next_lookup+";"+tap(*next_word["excerpt_controls"][0])
    next_preview = frame(next_selection,panel=0)
    whole_again = next_selection+";"+tap(*next_preview["excerpt_controls"][2])
    whole_preview = frame(whole_again,panel=0)
    assert frame(whole_again+";"+tap(*whole_preview["excerpt_controls"][1]),panel=0)["excerpt_saved"]
    both = target.read_bytes()
    assert both.count(b"<!-- if-ink-excerpt:1 ") == 2
    assert [line.rsplit(" ",1)[-1] for line in both.decode().splitlines() if line.startswith("## ")] == ["（1）","（2）"]
    delete = tap(*actions["excerpt_controls"][1])
    delete_and_confirm = sheet+";"+delete+";"+delete
    frame(delete_and_confirm,PICO_TEST_RENAME_FAIL_TO="/sdcard/excerpts/摘录·Example.md")
    assert backup.read_bytes() == both
    frame(path="",view="book-9",panel=0)
    assert target.read_bytes() == both
    frame(delete_and_confirm,PICO_TEST_FSYNC_FAIL="1")
    assert target.read_bytes() == both
    frame(delete_and_confirm)
    last = target.read_bytes()
    assert last.count(b"<!-- if-ink-excerpt:1 ") == 1
    assert "接着又写了一句。".encode() in last

    # A failed final unlink keeps the excerpt and its underline. A stale backup
    # must never bring back an archive once its final excerpt is deleted.
    backup.write_bytes(both)
    frame(delete_and_confirm,PICO_TEST_UNLINK_FAIL="/sdcard/excerpts/摘录·Example.md")
    assert target.read_bytes() == last
    assert darker_mark(plain,body_pixels())
    backup.write_bytes(both)
    assert frame(delete_and_confirm+";k,1,0,0,0")["excerpt_panel"] == CLOSED
    assert image.read_bytes()[342*170:342*1080] == plain
    assert not target.exists() and not backup.exists()
    assert frame(path="",view="book-9",panel=0)["document_count"] == 0
    assert book.is_file() and body_pixels() == plain

    # Creating an excerpt again restores the archive. A different source with
    # the same stem must still keep a separate file.
    assert frame(save,panel=0)["excerpt_saved"]
    assert target.read_bytes() == original
    assert darker_mark(plain,body_pixels())
    md = "/sdcard/markdown/Example.md"
    def begin(path, action=lookup, **options):
        result=frame(action,path=path,panel=0,**options)
        assert result["dictionary_open"],path
        event=action+";"+tap(*result["excerpt_controls"][0])
        selected=frame(event,path=path,panel=0,**options)
        assert selected["excerpt_panel"] == PREVIEW,path
        return event,selected

    md_plain = body_pixels(path=md)
    md_event,md_select=begin(md)
    md_event += ";"+tap(*md_select["excerpt_controls"][2])
    md_select = frame(md_event,path=md,panel=0)
    assert md_select["excerpt_text"] == "独立的文档正文。\n接着还有一句。"
    md_save=md_event+";"+tap(*md_select["excerpt_controls"][1])
    frame(md_save,path=md,panel=0)
    frame(md_save,path=md,panel=0)
    assert darker_mark(md_plain,body_pixels(path=md))
    variants = [path for path in (card/"excerpts").glob("摘录·Example*.md") if path != target]
    assert len(variants) == 1 and variants[0].read_text().count("<!-- if-ink-excerpt:1 ") == 1
    md_sheet=enter+";"+hold(*frame(enter,path=md)["excerpt_controls"][2])
    md_actions=frame(md_sheet,path=md)
    assert frame(md_sheet+";"+tap(*md_actions["excerpt_controls"][0]),path=md)["excerpt_jump"]
    # EPUB selection resolves the same source block after the chapter is reloaded.
    with ZipFile(card / "books/Excerpt.epub","w") as epub:
        epub.writestr("META-INF/container.xml",
                      '<container><rootfiles><rootfile full-path="book.opf"/></rootfiles></container>')
        epub.writestr("book.opf", '<package><manifest><item id="body" href="body.xhtml" '
                      'media-type="application/xhtml+xml"/></manifest><spine>'
                      '<itemref idref="body"/></spine></package>')
        epub.writestr("body.xhtml", f"<html><body><p>{SENTENCE}下一句。</p></body></html>")
    epub = "/sdcard/books/Excerpt.epub"
    epub_plain = body_pixels(path=epub)
    epub_event,result=begin(epub)
    assert result["excerpt_text"] == SENTENCE
    frame(epub_event+";"+tap(*result["excerpt_controls"][1]),path=epub,panel=0)
    assert darker_mark(epub_plain,body_pixels(path=epub))
    epub_sheet=enter+";"+hold(*frame(enter,path=epub)["excerpt_controls"][2])
    result=frame(epub_sheet,path=epub)
    assert frame(epub_sheet+";"+tap(*result["excerpt_controls"][0]),path=epub)["excerpt_jump"]

    # Landscape dual columns map physical taps back to the same logical selection.
    (nvs / "book_screen").write_bytes(b"\x02")
    for reverse in (False,True):
        orient = {"PICO_SIM_READER_REVERSE":"1"} if reverse else {}
        def wide_tap(x,y):
            return tap(y,1215-x) if reverse else tap(683-y,x)
        physical = (87,1215-106) if reverse else (683-87,106)
        event,state = begin(SOURCE,hold(*physical),**orient)
        assert state["excerpt_text"] == SENTENCE
        assert frame(event+";"+tap(*state["excerpt_controls"][2]),panel=0,**orient)["excerpt_text"] == SENTENCE+"接着又写了一句。"
    (nvs / "book_screen").unlink()

    # One long paragraph crosses pages without changing the underlying resume anchor.
    continued = "/sdcard/books/Continued.txt"
    fragment = "书页上的文字沿着行缓缓展开，句子的意思仍在继续。"
    (card/"books/Continued.txt").write_text(fragment*26+"\n\n另一个自然段。\n")
    crossing,state=begin(continued)
    for _ in range(46):
        before = state["excerpt_text"]
        crossing += ";"+tap(*state["excerpt_controls"][10])
        state = frame(crossing,path=continued,panel=0)
        if state["reader_page"] > 0:
            break
        assert len(state["excerpt_text"])>len(before)
    assert state["reader_page"] > 0 and state["excerpt_panel"] == PREVIEW
    assert frame(panel=0,page=-1,path=continued)["reader_page"] == 0
    cancelled = frame(crossing+";"+tap(*state["excerpt_controls"][0]),path=continued,panel=0)
    assert cancelled["reader_page"] == 0 and cancelled["excerpt_panel"] == CLOSED
    whole_para = crossing+";"+tap(*state["excerpt_controls"][2])
    state = frame(whole_para,path=continued,panel=0)
    assert state["excerpt_text"] == fragment*26
    assert frame(whole_para+";"+tap(*state["excerpt_controls"][10]),path=continued,panel=0)["excerpt_text"] == fragment*26

    backwards,state = begin(continued,page=1)
    for _ in range(8):
        backwards += ";"+tap(*state["excerpt_controls"][3])
        state = frame(backwards,path=continued,panel=0,page=1)
        if state["reader_page"] == 0:
            break
    assert state["reader_page"] == 0 and state["excerpt_panel"] == PREVIEW
    assert frame(panel=0,page=-1,path=continued)["reader_page"] == 1
    before = [body_pixels(path=continued,page=i) for i in range(2)]
    (nvs/"book_screen").write_bytes(b"\x02")
    before_wide = body_pixels(path=continued)
    (nvs/"book_screen").unlink()
    selection = frame(whole_para,path=continued,panel=0)
    save_whole = whole_para+";"+tap(*selection["excerpt_controls"][1])+";w,1600,0,0,0"
    assert frame(save_whole,path=continued,panel=0)["excerpt_panel"] == CLOSED
    assert all(darker_mark(before[i],body_pixels(path=continued,page=i)) for i in range(2))
    listing = frame(enter,path=continued)
    detail = frame(enter+";"+tap(*listing["excerpt_controls"][2]),path=continued)
    assert detail["excerpt_panel"] == DETAIL
    pixels = image.read_bytes()
    # The condensed layout leaves room on this wrapped line until its gaps are justified.
    assert any((pixels[y*342+x//2]>>(4*(x&1)))&15 < 8
               for y in range(177,233) for x in range(638,648))

    (nvs/"book_screen").write_bytes(b"\x02")
    assert darker_mark(before_wide,body_pixels(path=continued))
    (nvs/"book_screen").unlink()

    book.unlink()
    catalog = frame(path="", view="book-9", panel=0)
    assert catalog["excerpt_catalog"] and catalog["document_count"] == 4
    assert target.is_file()
    # Authored children share a spine but have different anchors. Save in
    # reverse order across pages and spines to check both position keys.
    with ZipFile(card / "books/Nested.epub","w") as fixture:
        fixture.writestr("META-INF/container.xml",
                          '<container><rootfiles><rootfile full-path="book.opf"/></rootfiles></container>')
        fixture.writestr("book.opf", '<package><manifest>'
                         '<item id="nav" href="nav.xhtml" media-type="application/xhtml+xml" properties="nav"/>'
                         '<item id="body" href="body.xhtml" media-type="application/xhtml+xml"/>'
                         '<item id="tail" href="tail.xhtml" media-type="application/xhtml+xml"/>'
                         '</manifest><spine><itemref idref="body"/><itemref idref="tail"/></spine></package>')
        fixture.writestr("nav.xhtml", '<html><body><nav epub:type="toc"><ol><li>'
                         '<a href="body.xhtml">第一章</a><ol><li><a href="body.xhtml#one">第一节</a></li>'
                         '<li><a href="body.xhtml#two">第二节</a></li></ol></li>'
                         '<li><a href="tail.xhtml">第二章</a></li></ol></nav></body></html>')
        fixture.writestr("body.xhtml", '<html><body><p id="one">'+SENTENCE+
                          '</p><p id="two">这一句属于第二节。</p></body></html>')
        fixture.writestr("tail.xhtml", '<html><body><p>第二章的摘录。</p></body></html>')
    nested = "/sdcard/books/Nested.epub"
    for page, prefix, chapter in ((1,"k,2,0,0,0;",1),(1,"",0),(0,"",0)):
        sequence, selected = begin(nested,prefix+lookup,page=page)
        assert selected["reader_chapter"] == chapter, (page,prefix,chapter,selected["reader_chapter"],selected["excerpt_text"])
        assert frame(sequence+";"+tap(*selected["excerpt_controls"][1]),
                     path=nested,page=page,panel=0)["excerpt_saved"]
        if chapter:
            assert frame("k,0,0,0,0",path=nested,panel=0)["reader_chapter"] == 0
    outline = (card/"excerpts/摘录·Nested.md").read_text()
    headings = [line for line in outline.splitlines() if line.startswith("## ")]
    assert headings == ["## 第一章/第一节（1）","## 第一章/第二节（1）","## 第二章 （1）"], headings

    # A hold on an archived word opens the saved range. Both edges can be
    # extended to whole words, and an edit replaces the original record.
    (card/"books/Edit range.txt").write_text("First word. Middle holds. Final ending.\n\nSeparate paragraph.")
    source = "/sdcard/books/Edit range.txt"
    middle, first, final = hold(300,208), hold(110,208), hold(530,208)
    separate = hold(155,350)
    create_other, other_preview = begin(source,separate)
    assert other_preview["excerpt_text"] == "Separate paragraph."
    assert frame(create_other+";"+tap(*other_preview["excerpt_controls"][1]),path=source,panel=0)["excerpt_saved"]
    create, initial = begin(source,middle)
    assert initial["excerpt_text"] == "Middle holds."
    assert frame(create+";"+tap(*initial["excerpt_controls"][1]),path=source,panel=0)["excerpt_saved"]
    edited_archive = card/"excerpts/摘录·Edit range.md"
    records = "<!-- if-ink-excerpt:1 "
    header, earlier, later = edited_archive.read_text().split(records)
    assert "Middle holds" in earlier and "Separate paragraph" in later
    # Emulate an earlier archive in save order, with a date different from today.
    earlier_heading, earlier_quote = earlier.split("> ",1)
    earlier = "\n".join(earlier_heading.splitlines()[:2])+"\n2021-03-04\n\n> "+earlier_quote
    original_range = (header+records+later+records+earlier).encode()
    edited_archive.write_bytes(original_range)
    lookup_edit = frame(middle,path=source,panel=0)
    assert lookup_edit["dictionary_excerpt_label"] == "编辑摘录"
    edit, original_preview = begin(source,middle)
    assert original_preview["excerpt_text"] == "Middle holds."
    assert frame(edit+";"+middle,path=source,panel=0)["excerpt_text"] == "Middle holds."
    assert frame(edit+";"+separate,path=source,panel=0)["excerpt_text"] == "Middle holds."
    selected_right = frame(edit+";"+final,path=source,panel=0)
    assert selected_right["excerpt_text"] == "Middle holds. Final"
    expanded = f"{edit};{final};{first}"
    selected_both = frame(expanded,path=source,panel=0)
    assert selected_both["excerpt_text"] == "First word. Middle holds. Final"
    assert frame(expanded+";"+tap(*selected_both["excerpt_controls"][0]),path=source,panel=0)["excerpt_panel"] == CLOSED
    assert edited_archive.read_bytes() == original_range
    replace_range = expanded+";"+tap(*selected_both["excerpt_controls"][1])
    assert not frame(replace_range,path=source,panel=0,PICO_TEST_FSYNC_FAIL="1")["excerpt_saved"]
    assert edited_archive.read_bytes() == original_range
    assert frame(replace_range,path=source,panel=0)["excerpt_saved"]
    updated = edited_archive.read_text()
    assert updated.count(records) == 2
    final_header, updated_earlier, updated_later = updated.split(records)
    assert header == final_header and later == updated_later
    before_heading = earlier.split("\n",1)[1].split("> ",1)[0]
    after_heading, after_quote = updated_earlier.split("\n",1)[1].split("> ",1)
    assert before_heading == after_heading and "2021-03-04" in after_heading
    assert after_quote.strip() == r"First word\. Middle holds\. Final"
    assert frame(first,path=source,panel=0)["dictionary_excerpt_label"] == "编辑摘录"
    assert frame(hold(110,262),path=source,panel=0)["dictionary_excerpt_label"] == "摘录整句"

print("PASS: excerpt creation, editing, long-press extension, chapter numbering and archive recovery")
