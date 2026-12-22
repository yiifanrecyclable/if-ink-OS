#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Encode the original packed 4-bit splash as byte-count/value pairs."""
import argparse
from itertools import groupby
from pathlib import Path


def encode(raw: bytes) -> bytes:
    if len(raw) != 684 * 1216 // 2:
        raise ValueError("Expected a 684×1216 packed 4-bit boot splash")
    output = bytearray()
    for value, group in groupby(raw):
        count = sum(1 for _ in group)
        while count > 255:
            output.extend((255, value))
            count -= 255
        output.extend((count, value))
    return bytes(output)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    args.output.write_bytes(encode(args.source.read_bytes()))
