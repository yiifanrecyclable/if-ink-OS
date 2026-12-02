#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Build the sorted plain-text dictionary format used by Pico."""

import argparse
import csv
import gzip
import hashlib
import re
import struct
from pathlib import Path
from stardict_import import stardict_entries


def normalize_key(text):
    return text.strip().lower().replace("’", "'")


def prefix_pronunciation(pronunciation, definition):
    reading = " ".join((pronunciation or "").split()).strip("[]/")
    if not definition or not reading or len(reading.encode("utf-8")) > 189:
        return definition
    return f"[{reading}]\n{definition}"


def source_entries(source, ecdict):
    rows = csv.DictReader(source) if ecdict else csv.reader(source, delimiter="\t")
    for row in rows:
        if not ecdict and len(row) != 2:
            continue
        if ecdict:
            def rank(field):
                value = row.get(field)
                return int(value) if value and value.isdecimal() else 0

            if not re.fullmatch(r"[a-zA-Z]+(?:[-'’][a-zA-Z]+)*", row["word"] or ""):
                continue
            if not (row["tag"] or rank("collins") or rank("oxford") or
                    any(1 <= rank(field) <= 30000 for field in ("bnc", "frq"))):
                continue
            yield row["word"], prefix_pronunciation(row.get("phonetic"), row["translation"] or "")
        else:
            yield row


def file_entries(path, ecdict):
    with path.open(encoding="utf-8-sig", newline="") as source:
        yield from source_entries(source, ecdict)


def cedict_entries(path):
    entries = {}
    open_text = gzip.open if path.suffix == ".gz" else open
    with open_text(path, "rt", encoding="utf-8-sig") as source:
        for row in source:
            match = re.fullmatch(r"([^ ]+) ([^ ]+) \[(.+?)\] /(.+)/", row.strip())
            if not match:
                continue
            trad, simp, pinyin, meanings = match.groups()
            value = pinyin + "\n" + " / ".join(meanings.split("/"))
            for key in dict.fromkeys((trad, simp)):
                if not 1 <= len(key) <= 4 or not all(
                    0x3400 <= ord(c) <= 0x4dbf or 0x4e00 <= ord(c) <= 0x9fff or
                    0x20000 <= ord(c) <= 0x2ebef for c in key
                ):
                    continue
                values = entries.setdefault(key, [])
                if value not in values:
                    values.append(value)
    for key, values in entries.items():
        yield key, "\n".join(values)


def compile_dictionary(rows, *, source_language, target_language, phrases=False):
    if not all(re.fullmatch(r"[a-z]{2}", language) for language in (source_language,target_language)):
        raise ValueError("Use two lowercase letters for each language code")
    entries = {}
    for word, definition in rows:
        key = normalize_key(word)
        if phrases:
            key = re.sub(r" +", " ", key)
        key = key.encode("utf-8")
        definition = definition.replace("\\n", "\n").replace("\r", "")
        definition = re.sub(r"[\x00-\x09\x0b-\x1f\x7f-\x9f]", " ", definition).strip()
        data = definition.encode("utf-8")
        if 0 < len(key) < 92 and not any(b < 32 or (b == 32 and not phrases) for b in key) and data:
            if len(data) > 1023:
                data = data[:1020].decode("utf-8", "ignore").encode("utf-8") + b"..."
            entries.setdefault(key, key + b"\t" + data)
    if not 0 < len(entries) <= 1_000_000:
        raise ValueError("Dictionary must contain 1–1,000,000 entries")
    index, body = bytearray(), bytearray()
    data_start = 20 + 8 * len(entries)
    for key in sorted(entries):
        entry = entries[key]
        index += struct.pack("<II", data_start + len(body), len(entry))
        body += entry
    total = data_start + len(body)
    if total > 64 * 1024 * 1024:
        raise ValueError("Dictionary exceeds the 64 MiB device limit")
    directions = (source_language + target_language).encode("ascii")
    return struct.pack("<8sII4s", b"IFDICT2", len(entries), total, directions) + index + body


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    source_format = parser.add_mutually_exclusive_group()
    source_format.add_argument("--ecdict", action="store_true", help="read ECDICT CSV instead of UTF-8 TSV")
    source_format.add_argument("--stardict", action="store_true", help="read a StarDict .ifo and its companion files")
    source_format.add_argument("--cedict", action="store_true", help="read a CC-CEDICT text file or gzip export")
    parser.add_argument("--source-language", required=True, help="headword language, for example en")
    parser.add_argument("--target-language", required=True, help="definition language, for example zh")
    args = parser.parse_args()
    if args.source.resolve() == args.output.resolve() or args.output.suffix != ".ifdict":
        parser.error("choose a separate output file ending in .ifdict")
    if args.ecdict and (args.source_language,args.target_language) != ("en","zh"):
        parser.error("ECDICT translations are en → zh")
    if args.cedict and (args.source_language,args.target_language) != ("zh","en"):
        parser.error("CC-CEDICT translations are zh → en")
    try:
        if args.stardict:
            rows = stardict_entries(args.source,normalize_key)
        elif args.cedict:
            rows = cedict_entries(args.source)
        else:
            rows = file_entries(args.source,args.ecdict)
        data = compile_dictionary(rows, source_language=args.source_language, target_language=args.target_language,
                                  phrases=True)
        args.output.write_bytes(data)
    except (OSError, ValueError, EOFError) as exc:
        parser.exit(1, f"Cannot convert dictionary: {exc}\n")
    count = struct.unpack_from("<I", data, 8)[0]
    digest = hashlib.sha256(data)
    print(f"{count} entries  {len(data)} bytes  {digest.hexdigest()}  {args.output}")


if __name__ == "__main__":
    main()
