#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exercise the native bookshelf index through power-on and both real page controls."""
import json
import os
from pathlib import Path
import subprocess
import tempfile
from zipfile import ZipFile
from xml.sax.saxutils import escape

ROOT = Path(__file__).resolve().parents[1]
BINARY = Path(os.environ.get("PICO_SIM_RENDER", ROOT / "build/simulator/render")).resolve()

with tempfile.TemporaryDirectory(prefix="shelf-index-ui-", dir=ROOT / "build") as directory:
    work = Path(directory)
    card = work / "card"
    (work / "build/simulator/vfs/flash/books").mkdir(parents=True)
    (work / "build/simulator/titles.txt").touch()
    (card / "books/sub").mkdir(parents=True)
    (card / "markdown").mkdir()
    (card / "markdown/A00.md").write_text("A00 document.\n")
    for i in range(25):
        (card / f"books/sub/B{i:02}.txt").write_text("Sample book text. Many words.\n" * 48)

    def render(events="", view="book-0", path="", **fixtures):
        args = [str(BINARY), view, path, "0", "48", "build/simulator/frame.bin",
                "build/simulator/titles.txt", "0", "0", "builtin", events]
        env = {**os.environ, "PICO_SIM_CARD_ROOT": str(card), "PICO_SIM_SHELF_INDEX": "1", **fixtures}
        checked = subprocess.run(args, cwd=work, env=env, capture_output=True, text=True, check=True)
        return json.loads(checked.stdout)

    def pixels(x0, y0, x1, y1):
        frame = (work / "build/simulator/frame.bin").read_bytes()
        return b"".join(frame[y * 342 + x0 // 2:y * 342 + x1 // 2] for y in range(y0, y1))

    catalog = card / ".readpico/shelf.ifx"
    seeded = render()
    standard_rule = bytes([0x55]) * 684
    assert pixels(0, 127, 684, 129) == standard_rule
    assert pixels(0, 126, 684, 127) == bytes([0xff]) * 342
    assert seeded["pages"] == 3 and not seeded["shelf_indexed"] and catalog.is_file()
    assert seeded["book_sort_mode"] == 3
    first = render()
    assert first["pages"] == 3 and first["shelf_indexed"] and first["book_items"][0].endswith("B00.txt")
    ready_frame = (work / "build/simulator/frame.bin").read_bytes()
    prepared = render(PICO_SIM_SHELF_STARTUP="1")
    assert prepared["shelf_indexed"] and prepared["book_items"] == first["book_items"]
    assert (work / "build/simulator/frame.bin").read_bytes()[56*342:] == ready_frame[56*342:]
    assert pixels(48,1074,68,1098) == b"\xff" * 240
    assert pixels(74,1086,76,1087) == b"\x99"
    stroke = pixels(606,1086,614,1087)
    assert sum(nibble == 0 for byte in stroke for nibble in (byte & 15, byte >> 4)) >= 5
    for event in ("k,2,0,0,0", "t,628,1087,628,1087", "t,610,1086,610,1086"):
        second = render(event)
        assert second["shelf_indexed"] and second["pages"] == 3 and second["reader_page"] == 1, second
    third = render("k,2,0,0,0;k,2,0,0,0")
    assert third["shelf_indexed"] and third["reader_page"] == 2
    opened = render("k,2,0,0,0;t,100,300,100,300")
    assert opened["book_view"] == 10 and opened["book_path"].endswith("B09.txt"), opened
    returned = render("k,2,0,0,0;t,100,300,100,300;t,110,1105,110,1105")
    assert returned["book_view"] == 0 and returned["reader_page"] == 1, returned
    continued = render("k,2,0,0,0;t,100,300,100,300;t,342,1105,342,1105")
    assert continued["book_view"] == 1 and continued["book_path"].endswith("B09.txt"), continued
    updated = render()
    assert updated["book_items"][0].endswith("B09.txt") and updated["book_progresses"][0] == 0
    root_stamp = (card / "books").stat().st_mtime_ns
    (card / "books/sub/A00.txt").write_text("Added beneath an existing folder.\n" * 48)
    assert (card / "books").stat().st_mtime_ns == root_stamp
    assert render()["shelf_indexed"]
    sort = render("t,610,90,610,90;t,70,990,70,990;k,1,0,0,0")
    assert sort["book_sort_mode"] == 0 and not sort["content_sort_open"], sort
    assert sort["book_items"][0].endswith("A00.txt"), sort
    sorted_again = render()
    assert sorted_again["shelf_indexed"] and sorted_again["book_items"][0].endswith("A00.txt"), sorted_again
    catalog.write_bytes(catalog.read_bytes() + b"x")
    rebuilt = render()
    assert not rebuilt["shelf_indexed"] and rebuilt["pages"] == 3 and render()["shelf_indexed"]

    grid_icon = pixels(444,72,484,112)
    toggle = "t,464,90,464,90"
    documents = "t,257,90,257,90"
    books = "t,105,90,105,90"
    list_view = render(toggle)
    assert list_view["shelf_indexed"] and list_view["book_items"][0].endswith("A00.txt"), {
        key: list_view[key] for key in ("shelf_indexed", "book_items", "book_view", "shelf_geometry", "book_sort_mode")
    }
    rows = list_view["shelf_geometry"]
    first_row = rows[0]
    assert first_row[2] == 612 and first_row[4:] == [0] * 10, list_view
    assert len(rows) == 11 and 0 <= 1048 - (rows[-1][1]+rows[-1][3]+10) < first_row[3]+10
    list_icon = pixels(444,72,484,112)
    assert list_icon != grid_icon
    center = first_row[1] + first_row[3] // 2
    top, bottom = center - 22, center + 22
    title, file_format, ring = (pixels(a,top,b,bottom) for a,b in ((36,470),(480,600),(608,638)))
    assert min(min(byte & 15, byte >> 4) for byte in file_format) == 8
    assert set(ring) != {255}
    divider = first_row[1]+first_row[3]-1
    assert pixels(36,divider,648,divider+1) == bytes([0xbb])*306
    last_row = rows[-1]
    bottom_rule = last_row[1]+last_row[3]-1
    assert pixels(36,bottom_rule,648,bottom_rule+1) == bytes([0xff])*306
    assert render()["shelf_geometry"][0] == first_row
    doc_view = render(f"{documents};{toggle}")
    assert doc_view["book_view"] == 8
    assert pixels(0, 127, 684, 129) == standard_rule
    document_icon = pixels(444,72,484,112)
    assert document_icon != grid_icon and document_icon != list_icon
    assert all((byte & 15) >= 9 and byte >> 4 >= 9 for byte in document_icon)
    doc_center = doc_view["document_row_top"] + (doc_view["document_row_step"] - 10) // 2
    doc_top, doc_bottom = doc_center - 22, doc_center + 22
    assert pixels(36,doc_top,470,doc_bottom) == title and pixels(608,doc_top,638,doc_bottom) == ring
    assert pixels(480,doc_top,600,doc_bottom) != file_format
    unchanged = render(f"{documents};{toggle};{books}")
    assert unchanged["shelf_geometry"][0] == first_row, unchanged
    row_x, row_y, row_w, row_h = first_row[:4]
    x, y = row_x + row_w // 2, row_y + row_h // 2
    assert render(f"l,{x},{y},{x},{y}")["book_view"] == 3
    opened_from_list = render(f"t,{x},{y},{x},{y}")
    assert opened_from_list["book_view"] == 10 and opened_from_list["book_path"].endswith("A00.txt")
    assert opened_from_list["book_display_title"] == "A00"
    assert render("k,2,0,0,0")["reader_page"] == 1
    grid_again = render(toggle)
    assert 0 < grid_again["shelf_geometry"][0][2] < 612 and grid_again["shelf_geometry"][0][6] > 0
    assert render()["shelf_geometry"][0][2] == grid_again["shelf_geometry"][0][2]

    with ZipFile(card / "books/Z-author.epub", "w") as epub:
        epub.writestr("META-INF/container.xml", '<container><rootfiles><rootfile full-path="book.opf"/></rootfiles></container>')
        epub.writestr("book.opf", '<package xmlns:dc="http://purl.org/dc/elements/1.1/"><metadata><dc:title>  Z embedded &amp; <![CDATA[real]]> title  </dc:title><dc:creator>Test Author</dc:creator></metadata><manifest><item id="chapter" href="chapter.xhtml" media-type="application/xhtml+xml"/></manifest><spine><itemref idref="chapter"/></spine></package>')
        epub.writestr("chapter.xhtml", "<html><body><p>A book with an author.</p></body></html>")
    stat = (card / "books").stat()
    os.utime(card / "books", (stat.st_atime, stat.st_mtime + 2))
    render(toggle)
    last = render("k,2,0,0,0;k,2,0,0,0")
    assert last["shelf_indexed"] and last["reader_page"] == 2
    author_row = last["shelf_geometry"][4]
    author_center = author_row[1] + author_row[3] // 2
    assert set(pixels(52,author_center+8,320,author_row[1]+author_row[3])) != {255}
    assert last["shelf_titles"][4] == "Z embedded & real title"
    epub_format = pixels(480,author_center-22,600,author_center+22)
    assert min(min(byte & 15, byte >> 4) for byte in epub_format) == 8
    assert epub_format != file_format
    path = "/sdcard/books/Z-author.epub"
    assert render(view="book-10", path=path)["book_display_title"] == "Z embedded & real title"
    assert render(view="book-10", path=path, PICO_TEST_FOPEN_READ_FAIL=path)["book_display_title"] == "Z embedded & real title"
    assert render(f"t,342,1105,342,1105",view="book-10",path=path)["book_display_title"] == "Z embedded & real title"
    assert render(view="baseline-home")["home_featured_title"] == "Z embedded & real title"

    titles = work/"build/simulator/nvs/rp_titles"
    titles.mkdir(parents=True,exist_ok=True)
    title_key = 2166136261
    for byte in path.encode():
        title_key = ((title_key ^ byte)*16777619) & 0xffffffff
    (titles/f"t_{title_key:08x}").write_bytes(path.encode()+b"\0My own title\0")
    assert render(view="book-10",path=path)["book_display_title"] == "My own title"
    assert render(view="baseline-home")["home_featured_title"] == "My own title"

    (work / "build/simulator/nvs/read_pico/sys_size").write_bytes(bytes([160]))
    large = render()
    assert large["shelf_indexed"] and len(large["shelf_geometry"]) == 9

    previous_root_time = (card/"books").stat().st_mtime_ns
    metadata = {}
    for i, (embedded, expected) in enumerate((
        ("投资与中国(查理亲自作序！从文明现代化角度，解析中国未来的价值投资宝典)", "投资与中国"),
        ("生活札记【写尽世间的幽默，沉淀4年重磅长篇。既写生活，也写生活的道理】", "生活札记"),
        ("生活札记（修订版）", "生活札记（修订版）"),
        ("乡野纪事（黄昏返乡的人翻开旧日记。走过村道才明白，当年错过了多少值得记下的事。）", "乡野纪事"),
        ("作家榜经典：局外人（一个人在烈日下做出的选择。故事追问自由和孤独。） (经典文库)", "00-Metadata-4"),
        ("边城（这是一段过长的宣传文字。原始文件把括号截断了，已经无法确认后缀的结束位置。", "00-Metadata-5"),
    )):
        name = f"00-Metadata-{i}.epub"
        with ZipFile(card/"books"/name,"w") as epub:
            epub.writestr("META-INF/container.xml", '<container><rootfiles><rootfile full-path="book.opf"/></rootfiles></container>')
            epub.writestr("book.opf", f'<package xmlns:dc="http://purl.org/dc/elements/1.1/"><metadata><dc:title>{escape(embedded)}</dc:title></metadata></package>')
        metadata[f"/sdcard/books/{name}"] = expected
    stat = (card/"books").stat()
    os.utime(card/"books", ns=(stat.st_atime_ns,max(previous_root_time,stat.st_mtime_ns)+2_000_000_000))
    cold = render()
    assert cold["shelf_titles"][:len(metadata)] == list(metadata.values())
    assert cold["shelf_metadata_refreshes"] == 1
    warm = render()
    assert warm["shelf_titles"][:len(metadata)] == list(metadata.values())
    assert warm["shelf_metadata_refreshes"] == 0
    for path, expected in metadata.items():
        assert render(view="book-10",path=path)["book_display_title"] == expected
        assert render(view="book-10",path=path,PICO_TEST_FOPEN_READ_FAIL=path)["book_display_title"] == expected

    # A new process can show the cached natural first page before reconciling the whole folder.
    nested = card / "markdown/nested"
    nested.mkdir()
    for i in range(24):
        (nested / f"Doc {i:02}.md").write_text(f"## Document {i}\n\nBody paragraph.\n")
    document_index = card / ".readpico/doc-first.ifx"
    confirmed = render(view="book-8")
    assert confirmed["document_count"] == 25 and document_index.is_file(), confirmed
    startup = {"PICO_SIM_SHELF_STARTUP": "1", "PICO_SIM_PAUSE_DOCUMENT_LOADING": "1"}
    preview = render(view="book-8", **startup)
    assert preview["document_preview_rows"] == 12 and preview["document_count"] == 0, preview
    assert preview["document_items"] == confirmed["document_items"]
    started = render("t,170,208,170,208", view="book-8", **startup)
    assert started["book_view"] == 1 and started["book_path"] == confirmed["document_first"], started

    # Changes below the root are reconciled without treating the snapshot as the complete catalog.
    (nested / "Added.md").write_text("A document in a nested folder.\n")
    complete = render(view="book-8", PICO_SIM_SHELF_STARTUP="1")
    assert complete["document_count"] == 26 and not complete["document_preview_rows"], complete
    document_index.write_bytes(b"invalid")
    fallback = render(view="book-8", **startup)
    assert fallback["document_count"] == 26 and not fallback["document_preview_rows"], fallback
    assert fallback["document_items"] == complete["document_items"]
    # Leaving a prepared resumed book can immediately paint the same shelf covers as an idle shelf.
    resumed = render("t,58,90,58,90", view="book-1", path="/sdcard/books/sub/B00.txt",
                     PICO_SIM_READER_WAKE_PREPARE="1")
    assert resumed["book_view"] == 0 and resumed["shelf_indexed"], resumed
    resumed_covers = pixels(36, 175, 640, 1010)
    ready = render()
    assert resumed["book_items"] == ready["book_items"], resumed
    assert resumed_covers == pixels(36, 175, 640, 1010)
    resumed_doc = render("t,58,90,58,90", view="book-1", path="/sdcard/markdown/A00.md",
                         PICO_SIM_READER_WAKE_PREPARE="1", PICO_SIM_PAUSE_DOCUMENT_LOADING="1")
    assert resumed_doc["book_view"] == 8 and resumed_doc["document_first"], resumed_doc
    print("PASS native shelf: paging, layout, EPUB metadata, grouped refresh, cross-boot cache, title cleanup and overrides")
    print("PASS startup Documents: verified first page, direct opening, nested reconciliation and damaged cache fallback")
    print("PASS reader wake preparation: first shelf covers and Documents are available on return")
