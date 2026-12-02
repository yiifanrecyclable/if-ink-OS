#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Generate the optional bilingual keyboard dictionary from pinned local assets."""
import argparse
import csv
import gzip
import hashlib
import json
import re
import struct
from collections import defaultdict
from pathlib import Path

COMMON = set("文件 阅读 月度 你好 谢谢 书架 文档 笔记 设置 同步 搜索 书籍 文件夹 阅读记录 阅读进度 固件 字体 网络 中文 英文 词典 桌面 重命名 图片 锁屏 壁纸 图书 时间 日期 管理 用户 下载 安装".split())
HAN = re.compile(r"[\u4e00-\u9fff]{2,4}")
PINYIN = re.compile(r"[a-z]{1,32}")
ENGLISH = re.compile(r"[a-z]{4,22}")


def chinese_words(base, cedict):
    data = base.read_bytes()
    magic, count, reserved = struct.unpack_from("<8sII", data)
    if magic != b"IFPY001\0" or reserved or len(data) != 16 + count * 64:
        raise ValueError("Expected the existing IFPY001 phrase resource")
    entries = defaultdict(dict)
    for at in range(16, len(data), 64):
        key = data[at:at+33].split(b"\0", 1)[0].decode()
        word = data[at+33:at+64].split(b"\0", 1)[0].decode()
        entries[key][word] = (word not in COMMON, False, len(word), word)
    with gzip.open(cedict, "rt", encoding="utf-8-sig") as source:
        for row in source:
            match = re.match(r"\S+ (\S+) \[([^\]]+)\] /", row)
            if not match:
                continue
            word, reading = match.groups()
            if not HAN.fullmatch(word) or len(reading.split()) != len(word):
                continue
            syllables = [p.replace("u:", "v") for p in reading.lower().split()]
            if any(not re.fullmatch(r"[a-z]+[1-5]", p) for p in syllables):
                continue
            key = "".join(p[:-1] for p in syllables)
            if PINYIN.fullmatch(key):
                entries[key].setdefault(word, (word not in COMMON, True, len(word), word))
    rows = []
    for key, choices in sorted(entries.items()):
        added = 0
        for word, (ordinary, supplemental, _, _) in sorted(choices.items(), key=lambda item: item[1]):
            if ordinary and supplemental:
                if added == 4:
                    break
                added += 1
            rows.append((key, word))
    return rows


def english_words(ecdict):
    choices = {}
    with ecdict.open(encoding="utf-8-sig", newline="") as source:
        for row in csv.DictReader(source):
            word = row["word"].lower()
            if not ENGLISH.fullmatch(word):
                continue
            ranks = [int(row[f]) for f in ("bnc", "frq") if row[f] and row[f].isdigit() and int(row[f]) > 0]
            if ranks:
                rank = (min(ranks), len(word), word)
                choices[word] = min(rank, choices.get(word, rank))
    prefixes = defaultdict(list)
    for word in sorted(choices, key=choices.get)[:7000]:
        for length in range(3, len(word)):
            key = "@" + word[:length]
            if len(prefixes[key]) < 5:
                prefixes[key].append(word)
    return [(key, word) for key, words in sorted(prefixes.items()) for word in words]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--base", type=Path, required=True)
    parser.add_argument("--cedict", type=Path, required=True)
    parser.add_argument("--ecdict", type=Path, required=True)
    parser.add_argument("--ecdict-license", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--header", type=Path, required=True)
    parser.add_argument("--version", help="Optional version displayed on the device")
    args = parser.parse_args()
    if args.version is not None and not re.fullmatch(r"[0-9]{1,7}(?:\.[0-9]{1,7}){0,2}", args.version):
        parser.error("--version must have one to three numeric components, each at most seven digits")
    zh = chinese_words(args.base, args.cedict)
    en = english_words(args.ecdict)
    rows = en + zh
    if not all(0 < len(key) <= 32 and 0 < len(word.encode()) < 24 for key, word in rows):
        raise ValueError("Invalid candidate size")
    if not 0 < len(rows) <= 200000:
        raise ValueError("Candidate count exceeds the firmware limit")
    version = f"Version: {args.version}\n" if args.version else ""
    notice = (
        version +
        "if-ink OS bilingual keyboard dictionary\n"
        "Based on pypinyin 0.55.0 phrase data (MIT), CC-CEDICT (CC BY-SA 4.0), and ECDICT (MIT).\n"
        "Only words, tone-free pronunciation keys, and ranked English completions were extracted.\n"
        "pypinyin: https://github.com/mozillazg/python-pinyin\n"
        "CC-CEDICT by MDBG, Paul Andrew Denisowski, and contributors: "
        "https://www.mdbg.net/chinese/dictionary?page=cc-cedict\n"
        "ECDICT: https://github.com/skywind3000/ECDICT\n"
        "This combined dictionary is distributed under CC BY-SA 4.0.\n"
        "https://creativecommons.org/licenses/by-sa/4.0/\n\n"
        + args.base.with_suffix(".LICENSE.txt").read_text() + "\n"
        + args.ecdict_license.read_text()
    ).encode()
    if len(notice) > 8192:
        raise ValueError("Notice is too long")
    data = b"IFPY002\0" + struct.pack("<II", len(rows), len(notice))
    data += b"".join(key.encode().ljust(33,b"\0") + word.encode().ljust(31,b"\0") for key, word in rows)
    data += notice
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_bytes(data)
    args.output.with_name("NOTICE.txt").write_bytes(notice)
    digest = hashlib.sha256(data)
    if args.version:
        args.output.with_name("latest.json").write_text(
            json.dumps(dict(version=args.version, bytes=len(data), sha256=digest.hexdigest())) + "\n",
            encoding="utf-8",
        )
    args.header.write_text(
        "/* SPDX-License-Identifier: Apache-2.0 */\n#pragma once\n"
        f'#define INPUT_DICTIONARY_VERSION "{args.version or ""}"\n'
        f"#define INPUT_DICTIONARY_BYTES {len(data)}u\n"
        "#define INPUT_DICTIONARY_SHA256 {" + ", ".join(f"0x{b:02x}" for b in digest.digest()) + "}\n",
        encoding="utf-8",
    )
    print(f"{len(zh)} Chinese candidates, {len(en)} ranked English completions, {len(data)} bytes, SHA-256 {digest.hexdigest()}")


if __name__ == "__main__":
    main()
