#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Build the independently downloadable dictionary packages and their pinned identities."""

import argparse
from collections import defaultdict
import csv
import gzip
import hashlib
from itertools import chain
from pathlib import Path
import re
import struct
import unicodedata
from urllib.parse import quote
from zipfile import ZipFile

from build_ifdict import cedict_entries, compile_dictionary, file_entries, normalize_key, prefix_pronunciation
from stardict_import import stardict_entries


PACKAGES = (("ECDICT","en","zh"), ("CC-CEDICT","zh","en"),
            ("IF简明中文词典","zh","zh"), ("Princeton WordNet 3.0","en","en"))


def expanded_ecdict(source):
    headword = re.compile(r"[a-z]+(?:[-' ][a-z]+)*", re.ASCII)
    han = re.compile(r"[\u3400-\u9fff\U00020000-\U0002ebef]")
    with source.open(encoding="utf-8-sig", newline="") as stream:
        for row in csv.DictReader(stream):
            word = re.sub(r" +", " ", normalize_key(row["word"] or ""))
            translation = row["translation"] or ""
            if headword.fullmatch(word) and han.search(translation):
                yield word, prefix_pronunciation(row.get("phonetic"), translation)


def mark_pinyin(line):
    def mark(match):
        syllable, tone = match.groups()
        syllable = syllable.replace("u:", "ü").replace("U:", "Ü").replace("v", "ü").replace("V", "Ü")
        if tone == "5":
            return syllable
        plain = syllable.lower()
        for vowel in ("a", "e", "ou"):
            at = plain.find(vowel)
            if at >= 0:
                break
        else:
            at = max((i for i, c in enumerate(plain) if c in "aeiouü"), default=len(plain) - 1)
        marks = {"1": "\u0304", "2": "\u0301", "3": "\u030c", "4": "\u0300"}
        return unicodedata.normalize("NFC", syllable[:at + 1] + marks[tone] + syllable[at + 1:])
    return re.sub(r"(?<![A-Za-z:])([A-Za-z:]+)([1-5])(?![0-9])", mark, line)


def marked_cedict(source):
    for word, definition in cedict_entries(source):
        parts = definition.splitlines()
        for i in range(0, len(parts), 2):
            parts[i] = mark_pinyin(parts[i])
        yield word, prefix_pronunciation(parts[0],"\n".join(parts[1:]))


def native_chinese_entries(path, cedict):
    from opencc import OpenCC

    convert = OpenCC("t2s.json").convert
    aliases, readings = defaultdict(dict), {}
    read = gzip.open if cedict.suffix == ".gz" else open
    with read(cedict, "rt", encoding="utf-8-sig") as lines:
        for row in lines:
            match = re.match(r"([^ ]+) ([^ ]+) \[(.+?)\] /", row)
            if not match:
                continue
            trad, simp, pinyin = match.groups()
            canonical = convert(simp)
            if convert(trad) == canonical:
                aliases[canonical].update(dict.fromkeys((trad, simp)))
            reading = mark_pinyin(pinyin)
            for spelling in (trad, simp):
                readings.setdefault(spelling, reading)

    def han(word):
        return word and all(0x3400 <= ord(c) <= 0x4dbf or 0x4e00 <= ord(c) <= 0x9fff or
                            0x20000 <= ord(c) <= 0x2ebef for c in word)

    def self_reference(sense, key):
        match = re.fullmatch(
            r"""[「『“"]?([^「」『』“”，。；]+?)[」』”"]?的(?:简化字|简体字|繁体字|异体字|简化形式)[。.]?""",
            sense,
        )
        return bool(match and match[1] == key)

    entries, original_words = defaultdict(dict), defaultdict(dict)
    with gzip.open(path, "rt", encoding="utf-8") as lines:
        for row in lines:
            if row.startswith("#"):
                continue
            word, _, hint, *senses = row.rstrip("\n").split("\t")
            if not han(word):
                continue
            key = convert(word)
            aliases[key][word] = None
            definitions = [convert(sense.strip()) for sense in senses if sense.strip()]
            if not definitions and hint.strip():
                definitions = [convert(hint.strip())]
            substantive = [sense for sense in definitions if not self_reference(sense, key)]
            if substantive:
                original_words[key][word] = None
                entries[key].update(dict.fromkeys(substantive))

    for word, senses in entries.items():
        if not senses:
            continue
        definition = "\n".join(senses)
        original_readings = dict.fromkeys(readings[key] for key in original_words[word] if key in readings)
        primary = readings.get(word) or next(iter(original_readings), "")
        simplified_reading = " / ".join(dict.fromkeys(filter(None, (primary, *original_readings))))
        for key in dict.fromkeys((word, *aliases[word])):
            if not han(key):
                continue
            pinyin = simplified_reading if key == word else readings.get(key) or primary
            yield key, prefix_pronunciation(pinyin, definition)


def wordnet_entries(path, ecdict):
    senses = defaultdict(dict)
    with ZipFile(path) as archive:
        for pos, suffix in (("noun", "n"), ("verb", "v"), ("adj", "adj"), ("adv", "adv")):
            with archive.open(f"wordnet/data.{pos}") as lines:
                for raw in lines:
                    if raw.startswith(b"  "):
                        continue
                    fields, sep, gloss = raw.decode("ascii").partition(" | ")
                    row = fields.split()
                    if not sep or len(row) < 4:
                        continue
                    count = int(row[3], 16)
                    definition = f"{suffix}. {gloss.strip()}"
                    for head in row[4:4 + count * 2:2]:
                        word = re.sub(r"\([ap]\)$|\(ip\)$", "", head).replace("_", " ").lower()
                        if re.fullmatch(r"[a-z]+(?:[-' ][a-z]+)*", word):
                            senses[word].setdefault(definition)
            with archive.open(f"wordnet/{pos}.exc") as aliases:
                for line in aliases:
                    head, *roots = line.decode("ascii").strip().split()
                    head = head.replace("_", " ").lower()
                    if re.fullmatch(r"[a-z]+(?:[-' ][a-z]+)*", head):
                        for root in roots:
                            senses[head].update(senses.get(root.replace("_", " ").lower(), {}))
    readings = {}
    with ecdict.open(encoding="utf-8-sig", newline="") as stream:
        for row in csv.DictReader(stream):
            key = normalize_key(row["word"] or "")
            if key in senses and row.get("phonetic"):
                readings.setdefault(key, row["phonetic"])
    for word, definitions in senses.items():
        if definitions:
            yield word, prefix_pronunciation(readings.get(word), "\n".join(definitions))


def emit_header(output, header):
    lines = ["/* SPDX-License-Identifier: Apache-2.0 */", "#pragma once", "#define DICTIONARY_CATALOG_RESOURCES {"]
    sums = []
    for stem, source, target in PACKAGES:
        name = f"{stem}.ifdict"
        data = (output / name).read_bytes()
        if data[:8] != b"IFDICT2\0" or data[16:20] != (source+target).encode("ascii"):
            raise ValueError(f"Unexpected language metadata in {name}")
        digest = hashlib.sha256(data).digest()
        tag = digest.hex()[:12]
        fixture = "PICO_SIM_DICTIONARY_" + re.sub(r"[^A-Z0-9]+", "_", stem.upper()).rstrip("_")
        lines.extend([
            "    {",
            f'        .url = "https://ifink.revcloud.top/resources/dictionaries/{tag}/{quote(name)}",',
            f'        .fixture = "{fixture}",',
            f'        .path = DICTIONARY_DIR "/{name}", .temporary = DICTIONARY_DIR "/.standard-dictionary.part",',
            f'        .bytes = {len(data)}u, .dictionary = true, .source = "{source}",',
            "        .digest = (const uint8_t[]){" + ", ".join(f"0x{b:02x}" for b in digest) + "},",
            "    },",
        ])
        print(f"{name}: {struct.unpack_from('<I',data,8)[0]} entries, {len(data)} B, {digest.hex()}")
        sums.append(f"{digest.hex()}  {name}\n")
    header.write_text("".join(line + (" \\\n" if i >= 2 else "\n") for i, line in enumerate(lines)) + "}\n")
    (output / "SHA256SUMS").write_text("".join(sums),encoding="utf-8")


def package_notice(args, stem):
    if stem == "ECDICT":
        return ("English–Chinese. ECDICT by Linwei. Expanded from the upstream CSV. Retains the first edition and adds English headwords with Chinese translations.\n"
                "Source: https://github.com/skywind3000/ECDICT/tree/61e71e9384e45358a905e7d08f9d81d6e7f4cb36\n"
                + args.ecdict_license.read_text(encoding="utf-8"))
    if stem == "Princeton WordNet 3.0":
        with ZipFile(args.wordnet) as archive:
            return ("English–English. Princeton University WordNet 3.0. "
                    "Glosses indexed by lemma and listed exception forms. Pronunciations, when available, are from ECDICT by Linwei.\n"
                    "Sources: https://wordnet.princeton.edu/ and https://github.com/skywind3000/ECDICT\n"
                    + archive.read("wordnet/LICENSE").decode("utf-8") + "\n"
                    + args.ecdict_license.read_text(encoding="utf-8"))
    cedict = ("CC-CEDICT by MDBG and its contributors, based on CEDICT (Paul Andrew Denisowski).\n"
              "Source: https://www.mdbg.net/chinese/dictionary?page=cc-cedict\n")
    if stem == "CC-CEDICT":
        text = "Chinese–English. Converted to ifdict with marked pinyin and simplified/traditional headwords.\n" + cedict
    elif args.zh_stardict:
        text = args.zh_notice.read_text(encoding="utf-8")
    else:
        text = ("Chinese–Chinese. Derived from Chinese Wiktionary contributors via Wiktextract/Kaikki, "
                "using LinguPengu's Chinese gloss dataset.\n"
                "Sources: https://zh.wiktionary.org/ and https://kaikki.org/zhwiktionary/\n"
                "Wiktextract: https://github.com/tatuylonen/wiktextract\n"
                "OpenCC: https://github.com/BYVoid/OpenCC\n"
                "LinguPengu snapshot: https://github.com/HenryYHong/dushu/tree/2b0bffa409f3b038d877f548649051a4ef41db9f\n"
                "if-ink OS converted definitions and headwords to simplified Chinese with OpenCC t2s, kept traditional lookup aliases, merged senses, and removed self-references.\n"
                "Added alternate headwords and marked pinyin from:\n" + cedict)
    return text + "\nCreative Commons Attribution-ShareAlike 4.0 International.\nhttps://creativecommons.org/licenses/by-sa/4.0/\n"


def with_notice(data, notice):
    text = notice.encode("utf-8")
    # 原查词索引无需改变；尾部授权文字随每份词典分发。
    # The lookup index stays intact, and the attribution travels with each copy.
    total = len(data) + len(text) + 12
    if total > 64 * 1024 * 1024:
        raise ValueError("Dictionary plus attribution exceeds 64 MiB")
    return data[:12] + struct.pack("<I", total) + data[16:] + text + struct.pack("<8sI", b"IFATTR1", len(text))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--ecdict", type=Path, required=True)
    parser.add_argument("--ecdict-license", type=Path, required=True)
    parser.add_argument("--cedict", type=Path, required=True)
    chinese = parser.add_mutually_exclusive_group(required=True)
    chinese.add_argument("--zh-stardict", type=Path)
    chinese.add_argument("--zh-native", type=Path, help="LinguPengu Mandarin definition TSV.gz")
    parser.add_argument("--zh-notice", type=Path, help="attribution to accompany a custom CC BY-SA Chinese StarDict source")
    parser.add_argument("--wordnet", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--header", type=Path, required=True)
    args = parser.parse_args()
    if args.zh_stardict and not args.zh_notice:
        parser.error("--zh-stardict requires --zh-notice")
    args.output.mkdir(parents=True, exist_ok=True)
    chinese_rows = stardict_entries(args.zh_stardict, normalize_key) if args.zh_stardict else native_chinese_entries(args.zh_native, args.cedict)
    english_rows = chain(file_entries(args.ecdict, True), expanded_ecdict(args.ecdict))
    sources = (english_rows, marked_cedict(args.cedict), chinese_rows, wordnet_entries(args.wordnet,args.ecdict))
    for (stem, source, target), rows in zip(PACKAGES, sources):
        notice = package_notice(args, stem)
        data = compile_dictionary(rows, source_language=source, target_language=target, phrases=True)
        (args.output / f"{stem}.ifdict").write_bytes(with_notice(data,notice))
        (args.output / f"{stem}.NOTICE.txt").write_text(notice, encoding="utf-8")
    emit_header(args.output, args.header)


if __name__ == "__main__":
    main()
