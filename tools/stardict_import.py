# SPDX-License-Identifier: Apache-2.0
"""Read the published StarDict flat-file format on the computer."""

from contextlib import contextmanager
import gzip
from html.parser import HTMLParser
import re
import struct
import tempfile


MAX_WORDS = 1_000_000
MAX_DATA = 8 * 1024 * 1024
MAX_EXPANDED_DATA = 1024 * 1024 * 1024


class PlainText(HTMLParser):
    blocks = {"br", "div", "p", "li", "tr", "def", "deftext", "ex", "blockquote"}
    hidden = {"script", "style", "rref"}

    def __init__(self):
        super().__init__(convert_charrefs=True)
        self.parts = []
        self.ignored = None

    def handle_starttag(self, tag, attrs):
        if not self.ignored:
            if tag in self.hidden:
                self.ignored = tag
            elif tag in self.blocks:
                self.parts.append("\n")

    def handle_endtag(self, tag):
        if self.ignored == tag:
            self.ignored = None
        elif not self.ignored and tag in self.blocks:
            self.parts.append("\n")

    def handle_data(self, data):
        if not self.ignored:
            self.parts.append(re.sub(r"\s+", " ", data))

    def text(self):
        return "\n".join(line.strip() for line in "".join(self.parts).splitlines() if line.strip())


def read_info(path):
    with path.open("rb") as source:
        raw = source.read(64 * 1024 + 1)
    if len(raw) > 64 * 1024:
        raise ValueError("StarDict .ifo exceeds 64 KiB")
    lines = raw.decode("utf-8-sig").splitlines()
    if not lines or lines[0] != "StarDict's dict ifo file":
        raise ValueError("expected a StarDict flat dictionary .ifo file")
    fields = dict(line.split("=", 1) for line in lines[1:] if "=" in line)
    version = fields.get("version")
    bits = fields.get("idxoffsetbits", "32")
    if version not in {"2.4.2", "3.0.0"} or bits not in {"32", "64"} or (
        bits == "64" and version != "3.0.0"
    ):
        raise ValueError("unsupported StarDict version or index offset width")
    return fields, struct.Struct(">QI" if bits == "64" else ">II")


def count_field(fields, key, minimum, maximum):
    value = int(fields.get(key, "0"))
    if not minimum <= value <= maximum:
        raise ValueError(f"invalid StarDict {key}")
    return value


def read_records(raw, record, count, label):
    at = 0
    for _ in range(count):
        end = raw.find(b"\0", at, at + 256)
        if end <= at or end + 1 + record.size > len(raw):
            raise ValueError(f"invalid or truncated StarDict {label} record")
        yield raw[at:end].decode("utf-8"), record.unpack_from(raw, end + 1)
        at = end + 1 + record.size
    if at != len(raw):
        raise ValueError(f"StarDict {label} has more records than declared")


@contextmanager
def definition_file(path):
    raw = path.with_suffix(".dict")
    if raw.is_file():
        with raw.open("rb") as source:
            yield source, raw.stat().st_size
        return
    with gzip.open(path.with_suffix(".dict.dz"), "rb") as source, tempfile.TemporaryFile() as expanded:
        while block := source.read(1024 * 1024):
            if expanded.tell() + len(block) > MAX_EXPANDED_DATA:
                raise ValueError("expanded StarDict .dict.dz exceeds 1 GiB")
            expanded.write(block)
        yield expanded, expanded.tell()


def definition_text(raw, sequence):
    parts = []
    at = 0
    field = 0
    while at < len(raw) or (sequence and field < len(sequence)):
        if sequence:
            kind = sequence[field]
            field += 1
        else:
            kind = chr(raw[at])
            at += 1
        if sequence and field == len(sequence):
            value = raw[at:]
            at = len(raw)
        elif "A" <= kind <= "Z":
            if len(raw) - at < 4:
                raise ValueError("truncated StarDict binary field length")
            size = struct.unpack_from(">I", raw, at)[0]
            at += 4
            if size > len(raw) - at:
                raise ValueError("StarDict binary field exceeds its entry")
            value = raw[at:at + size]
            at += size
        elif "a" <= kind <= "z":
            end = raw.find(b"\0", at)
            if end < 0:
                raise ValueError("unterminated StarDict text field")
            value = raw[at:end]
            at = end + 1
        else:
            raise ValueError("invalid StarDict field type")

        if kind in "mtyghxk":
            text = value.decode("utf-8")
            if kind in "ghxk":
                parser = PlainText()
                parser.feed(text)
                parser.close()
                text = parser.text()
            if text.strip():
                parts.append(text.strip())
    return "\n".join(parts)


def stardict_entries(path, normalize_key):
    if path.suffix.lower() != ".ifo":
        raise ValueError("select the StarDict .ifo file")
    fields, record = read_info(path)
    count = count_field(fields, "wordcount", 1, MAX_WORDS)
    size = count_field(fields, "idxfilesize", count * (record.size + 2), count * (record.size + 256))
    sequence = fields.get("sametypesequence", "")
    if sequence and not re.fullmatch("[A-Za-z]+", sequence):
        raise ValueError("invalid StarDict sametypesequence")

    idx = path.with_suffix(".idx")
    open_index = idx.open("rb") if idx.is_file() else gzip.open(path.with_suffix(".idx.gz"), "rb")
    with open_index as stream:
        raw_index = stream.read(size + 1)
    if len(raw_index) != size:
        raise ValueError("StarDict .idx size does not match .ifo")

    entries = {}
    keys = []
    with definition_file(path) as (stream, total):
        for word, (offset, length) in read_records(raw_index, record, count, ".idx"):
            key = normalize_key(word)
            keys.append(key)
            if length > MAX_DATA or offset > total or length > total - offset:
                raise ValueError(f"invalid StarDict definition bounds for {word!r}")
            stream.seek(offset)
            raw = stream.read(length)
            if len(raw) != length:
                raise ValueError(f"truncated StarDict definition for {word!r}")
            text = definition_text(raw, sequence)
            if text:
                entries.setdefault(key, {}).setdefault(text)

    synonyms = path.with_suffix(".syn")
    count = count_field(fields, "synwordcount", 0, MAX_WORDS)
    if count or synonyms.is_file():
        size = synonyms.stat().st_size
        if not count * 6 <= size <= count * 260:
            raise ValueError("StarDict .syn size does not match .ifo")
        aliases = {}
        with synonyms.open("rb") as stream:
            for word, (target,) in read_records(stream.read(size + 1), struct.Struct(">I"), count, ".syn"):
                if target >= len(keys):
                    raise ValueError(f"StarDict synonym index out of range for {word!r}")
                sources = entries.get(keys[target])
                key = normalize_key(word)
                if sources and key not in entries:
                    aliases.setdefault(key, {}).update(sources)
        entries.update(aliases)

    for key, senses in entries.items():
        yield key, "\n".join(senses)
