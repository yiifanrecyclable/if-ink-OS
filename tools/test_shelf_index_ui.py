#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exercise the native bookshelf index through power-on and both real page controls."""
import json
import os
from pathlib import Path
import subprocess
import tempfile
from zipfile import ZipFile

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

    def render(events=""):
        args = [str(BINARY), "book-0", "", "0", "48", "build/simulator/frame.bin",
                "build/simulator/titles.txt", "0", "0", "builtin", events]
        env = {**os.environ, "PICO_SIM_CARD_ROOT": str(card), "PICO_SIM_SHELF_INDEX": "1"}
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
    for event in ("k,2,0,0,0", "t,628,1087,628,1087"):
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
    title, date, ring = (pixels(a,top,b,bottom) for a,b in ((36,470),(480,600),(608,638)))
    assert set(date) == {255} and set(ring) != {255}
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
    assert pixels(480,doc_top,600,doc_bottom) != date
    unchanged = render(f"{documents};{toggle};{books}")
    assert unchanged["shelf_geometry"][0] == first_row, unchanged
    row_x, row_y, row_w, row_h = first_row[:4]
    x, y = row_x + row_w // 2, row_y + row_h // 2
    assert render(f"l,{x},{y},{x},{y}")["book_view"] == 3
    opened_from_list = render(f"t,{x},{y},{x},{y}")
    assert opened_from_list["book_view"] == 10 and opened_from_list["book_path"].endswith("A00.txt")
    assert render("k,2,0,0,0")["reader_page"] == 1
    grid_again = render(toggle)
    assert 0 < grid_again["shelf_geometry"][0][2] < 612 and grid_again["shelf_geometry"][0][6] > 0
    assert render()["shelf_geometry"][0][2] == grid_again["shelf_geometry"][0][2]

    with ZipFile(card / "books/Z-author.epub", "w") as epub:
        epub.writestr("META-INF/container.xml", '<container><rootfiles><rootfile full-path="book.opf"/></rootfiles></container>')
        epub.writestr("book.opf", '<package xmlns:dc="http://purl.org/dc/elements/1.1/"><metadata><dc:title>Z-author</dc:title><dc:creator>Test Author</dc:creator></metadata><manifest><item id="chapter" href="chapter.xhtml" media-type="application/xhtml+xml"/></manifest><spine><itemref idref="chapter"/></spine></package>')
        epub.writestr("chapter.xhtml", "<html><body><p>A book with an author.</p></body></html>")
    stat = (card / "books").stat()
    os.utime(card / "books", (stat.st_atime, stat.st_mtime + 2))
    render(toggle)
    last = render("k,2,0,0,0;k,2,0,0,0")
    assert last["shelf_indexed"] and last["reader_page"] == 2
    author_row = last["shelf_geometry"][4]
    author_center = author_row[1] + author_row[3] // 2
    assert set(pixels(52,author_center+8,320,author_row[1]+author_row[3])) != {255}

    (work / "build/simulator/nvs/read_pico/sys_size").write_bytes(bytes([160]))
    large = render()
    assert large["shelf_indexed"] and len(large["shelf_geometry"]) == 9
    print("PASS native shelf: indexed pagination, adaptive list density, EPUB authors, layout persistence, sorting and direct reading")
