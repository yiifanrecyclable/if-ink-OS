#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exercise EPUB directory jumps with the actual reader in the host simulator."""

import json
import os
from pathlib import Path
import subprocess
import tempfile
import zipfile

ROOT = Path(__file__).resolve().parents[1]
RENDER = ROOT / "build/simulator/render"


def make_book(path, names=None, overrides=None, ncx=None):
    # Two front pages precede the original NCX. The first is empty.
    names = names or [
        ("blank", "", ""),
        ("cover", "扉页", ""),
        ("preface", "译者序", "译者序"),
    ] + [(f"c{i}", f"第{i}章 正文", f"第{i}章") for i in range(1, 12)]
    manifest = "".join(
        f'<item id="{name}" href="{name}.xhtml" media-type="application/xhtml+xml"/>'
        for name, _, _ in names
    )
    spine = "".join(f'<itemref idref="{name}"/>' for name, _, _ in names)
    nav = "".join(
        f'<navPoint><navLabel><text>{title}</text></navLabel>'
        f'<content src="{name}.xhtml#start"/></navPoint>'
        for name, _, title in names if title
    )
    with zipfile.ZipFile(path, "w", compression=zipfile.ZIP_DEFLATED) as book:
        book.writestr("mimetype", "application/epub+zip")
        book.writestr("META-INF/container.xml",
                      '<container><rootfiles><rootfile full-path="book.opf"/>'
                      '</rootfiles></container>')
        book.writestr("book.opf",
                      f'<package><manifest>{manifest}'
                      '<item id="toc" href="toc.ncx" media-type="application/x-dtbncx+xml"/>'
                      f'</manifest><spine toc="toc">{spine}</spine></package>')
        book.writestr("toc.ncx", f"<ncx><navMap>{nav if ncx is None else ncx}</navMap></ncx>")
        for name, heading, _ in names:
            body = f'<h1 id="start">{heading}</h1><p>测试正文。</p>' if heading else ""
            if overrides and name in overrides:
                body = overrides[name]
            book.writestr(f"{name}.xhtml", f"<html><body>{body}</body></html>")


def tap(x, y):
    return f"t,{x},{y},{x},{y}"


def wide_tap(x, y, reverse):
    return tap(y, 1215 - x) if reverse else tap(683 - y, x)


def navpoint(title, anchor, children=""):
    return (f"<navPoint><navLabel><text>{title}</text></navLabel>"
            f'<content src="body.xhtml#{anchor}"/>{children}</navPoint>')


with tempfile.TemporaryDirectory(dir=ROOT / "build", prefix="epub-toc-start-") as temp:
    work = Path(temp)
    card = work / "card"
    nvs = work / "build/simulator/nvs/read_pico"
    (card / "books").mkdir(parents=True)
    nvs.mkdir(parents=True)
    make_book(card / "books/TOC.epub")
    make_book(card / "books/Heading.epub", [("chapter", "中", "中")], {
        "chapter": '<h1 id="start">中</h1><p>中</p>',
    })
    make_book(card / "books/Outline.epub", [
        ("intro", "前言", "前言"), ("introprose", "", ""), ("part", "题外话", "题外话"),
        ("late", "", ""), ("first", "", ""), ("appendix", "", ""),
        ("next", "正文", "正文"),
    ], {
        "introprose": "<p>前言的续页。</p><h2>普通段落内的小标题</h2>",
        "first": '<h2 id="first">第一章</h2><p>测试正文。</p>',
        "late": '<p>正文里的段落。</p><h2>页中小标题</h2>',
        "appendix": '<h2 id="appendix">附录 小故事</h2><p>测试正文。</p>',
        "next": "<p>" + "跳转目标之前的文字。" * 400 + '</p><h1 id="start">正文</h1><p>测试正文。</p>',
    })
    make_book(card / "books/Nested.epub", [("body", "", "")], {
        "body": '<h1 id="one">前言</h1><p>正文甲。</p><span id="one-a"></span>'
        '<p align="center">第一节</p><p>正文乙。</p>'
        '<h3 id="one-b">第二节</h3><p>正文丙。</p>'
        '<h1 id="two">下篇</h1><p>正文丁。</p><h2 id="two-a">第三节</h2><p>正文戊。</p>',
    }, ncx=navpoint("前言", "one", navpoint("第一节", "one-a") + navpoint("第二节", "one-b")) +
        navpoint("下篇", "two", navpoint("第三节", "two-a")))
    (work / "build/simulator/titles.txt").touch()

    def render(*events, view=2, reverse=False, name="TOC", px=48):
        env = {**os.environ, "PICO_SIM_CARD_ROOT": str(card)}
        env.pop("PICO_SIM_READER_REVERSE", None)
        if reverse:
            env["PICO_SIM_READER_REVERSE"] = "1"
        args = [str(RENDER), f"book-{view}", f"/sdcard/books/{name}.epub", "-1", str(px),
                "build/simulator/frame.bin", "build/simulator/titles.txt",
                "0", "0", "builtin", ";".join(events)]
        result = subprocess.run(args, cwd=work, env=env, capture_output=True,
                                text=True, check=True, timeout=25)
        return json.loads(result.stdout)

    # Compare the ink height of the same glyph in the bold chapter lead and the body.
    for landscape in (False, True):
        (nvs / "book_screen").write_bytes(bytes([int(landscape)]))
        width, top = (1216, 68) if landscape else (684, 164)
        for vertical in (False, True):
            (nvs / "book_vertical").write_bytes(bytes([int(vertical)]))
            for px in (60, 100):
                state = render(view=1, name="Heading", px=px)
                assert state["reader_chapter_lead_height"] == 214 and state["reader_page"] == 0
                frame = (work / "build/simulator/frame.bin").read_bytes()

                def ink_height(left, right, start, end):
                    rows = set()
                    for y in range(start, end):
                        for x in range(left, right):
                            raw_x, raw_y = (683 - y, x) if landscape else (x, y)
                            if ((frame[raw_y*342+raw_x//2] >> (4*(raw_x%2))) & 15) < 12:
                                rows.add(y)
                    assert rows, (landscape, vertical, px, left, right, start, end)
                    return max(rows) - min(rows) + 1

                if vertical:
                    edge = width - 36
                    title = ink_height(edge-144, edge-42, top, top+140)
                    body = ink_height(edge-276, edge-144, top, top+400)
                else:
                    title = ink_height(36, width-36, top+72, top+214)
                    body = ink_height(36, width-36, top+214, top+350)
                assert abs(title - body) <= 1, (landscape, vertical, px, title, body)
    (nvs / "book_vertical").unlink()
    (nvs / "book_screen").unlink()

    assert render()["toc_count"] == 12
    portrait_preface = render(tap(300, 259))
    assert portrait_preface["book_view"] == 1 and portrait_preface["reader_chapter"] == 2, portrait_preface
    assert portrait_preface["reader_section_caption"] == "译者序", portrait_preface
    assert portrait_preface["reader_chapter_lead_height"] == 214, portrait_preface
    portrait_start = render(tap(300, 189))
    assert portrait_start["book_view"] == 1 and portrait_start["reader_chapter"] == 1, portrait_start
    assert portrait_start["reader_page"] == 0 and not portrait_start["reader_note_open"], portrait_start
    assert portrait_start["reader_section_caption"] == "" and portrait_start["reader_chapter_lead_height"] == 0, portrait_start
    assert render(view=1)["reader_chapter"] == 1
    second_portrait = render(tap(480, 1060), tap(300, 189))
    assert second_portrait["book_view"] == 1 and second_portrait["reader_chapter"] == 13, second_portrait
    (nvs / "sys_size").write_bytes(bytes([160]))
    second_xl = render(tap(480, 1060), tap(300, 189))
    assert second_xl["book_view"] == 1 and second_xl["reader_chapter"] == 12, second_xl
    (nvs / "sys_size").unlink()

    for reverse in (False, True):
        (nvs / "book_screen").write_bytes(b"\x01")
        origin = 614 if reverse else 0
        next_page = wide_tap(origin + 422, 650, reverse)
        second = render(next_page, reverse=reverse)
        assert second["book_view"] == 2 and second["reader_page"] == 1, second
        chosen = render(next_page, wide_tap(origin + 300, 50, reverse), reverse=reverse)
        assert chosen["book_view"] == 1 and chosen["reader_chapter"] == 10, chosen
        start = render(wide_tap(origin + 300, 50, reverse), reverse=reverse)
        assert start["book_view"] == 1 and start["reader_chapter"] == 1, start
        assert start["reader_page"] == 0 and not start["reader_note_open"], start
        assert render(view=1, reverse=reverse)["reader_chapter"] == 1

    (nvs / "book_screen").unlink()
    parent = tap(60, 329)
    collapsed = render(name="Outline")
    no_children = render(tap(60, 259), name="Outline")
    assert no_children["book_view"] == 1 and no_children["reader_chapter"] == 0, no_children
    expanded = render(parent, name="Outline")
    assert collapsed["toc_rows"] == 4 and expanded["toc_rows"] == 6, (collapsed, expanded)
    assert collapsed["toc_count"] == expanded["toc_count"] == 3
    assert render(parent, parent, name="Outline")["toc_rows"] == 4
    part = render(parent, tap(98, 329), name="Outline")
    assert part["reader_chapter"] == 2 and part["reader_section_caption"] == "题外话", part
    first = render(parent, tap(300, 399), name="Outline")
    assert first["reader_chapter"] == 4 and first["reader_section_caption"] == "第一章", first
    assert first["reader_progress_status"].endswith(" · 第一章") and not first["reader_note_open"], first
    appendix = render(parent, tap(300, 469), name="Outline")
    assert appendix["reader_chapter"] == 5 and appendix["reader_section_caption"] == "附录 小故事", appendix
    assert render(view=1, name="Outline")["reader_chapter"] == 5
    sibling = render(parent, tap(300, 539), name="Outline")
    assert sibling["reader_chapter"] == 6 and sibling["reader_offset"] > 1000, sibling

    for reverse in (False, True):
        (nvs / "book_screen").write_bytes(b"\x01")
        origin = 614 if reverse else 0
        parent = wide_tap(origin + 60, 178, reverse)
        no_children = render(wide_tap(origin + 60, 114, reverse), reverse=reverse, name="Outline")
        assert no_children["book_view"] == 1 and no_children["reader_chapter"] == 0, no_children
        assert render(parent, reverse=reverse, name="Outline")["toc_rows"] == 6
        first = render(parent, wide_tap(origin + 300, 242, reverse), reverse=reverse, name="Outline")
        assert first["reader_chapter"] == 4 and first["reader_progress_status"].endswith(" · 第一章"), first

    (nvs / "book_screen").unlink()
    nested = render(name="Nested")
    assert nested["toc_rows"] == 3 and nested["toc_count"] == 5, nested
    first_parent, second_parent_open = tap(60, 259), tap(60, 469)
    assert render(first_parent, name="Nested")["toc_rows"] == 5
    assert render(first_parent, second_parent_open, name="Nested")["toc_rows"] == 6
    assert render(first_parent, second_parent_open, first_parent, name="Nested")["toc_rows"] == 4
    for screen in (0, 1, 2):
        (nvs / "book_screen").write_bytes(bytes([screen]))
        (nvs / "book_vertical").write_bytes(bytes([int(screen == 0)]))
        start = render(view=1, name="Nested")
        assert start["pages"] == 5, start
        if screen:
            expand, select = wide_tap(60, 114, False), wide_tap(300, 178, False)
            cover = wide_tap(300, 50, False)
            next_key = "k,0,0,0,0"
        else:
            expand, select = first_parent, tap(300, 329)
            cover = tap(300, 189)
            next_key = "k,2,0,0,0"
        target = render(expand, select, name="Nested")
        assert target["reader_chapter"] == 0 and target["reader_page"] == 1, target
        assert target["reader_section_caption"] == "第一节" and not target["reader_note_open"], target
        resumed = render(view=1, name="Nested")
        assert resumed["reader_page"] == 1 and resumed["reader_offset"] == target["reader_offset"], resumed
        turned = render(cover, next_key, name="Nested")
        assert turned["reader_page"] == 1 and turned["reader_offset"] == target["reader_offset"], turned

print("EPUB TOC: authored preface, first readable page, portrait and both landscape directions passed")
print("EPUB TOC: supplemental headings, collapse, authored anchors, resume and progress status passed")
print("EPUB TOC: nested NCX branches and forced fresh pages in portrait, landscape and two columns passed")
