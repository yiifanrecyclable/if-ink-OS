#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Verify the device splash decoder against the original framebuffer and damaged input."""
from pathlib import Path
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / "main/app_main.c").read_text()
start = source.index("static bool decode_boot_splash(")
decoder = source[start:source.index("\n#else", start)]
raw = root / "main/assets/loading_4bpp.bin"
harness = r"""
static size_t read_file(const char *path,uint8_t *buffer,size_t cap) {
    FILE *file = fopen(path,"rb");
    assert(file);
    const size_t length = fread(buffer,1,cap,file);
    assert(fgetc(file) == EOF && !ferror(file));
    assert(fclose(file) == 0);
    return length;
}

int main(int argc,char **argv) {
    enum { FRAME_BYTES = 684 * 1216 / 2 };
    static uint8_t expected[FRAME_BYTES], actual[FRAME_BYTES], packed[FRAME_BYTES];
    assert(argc == 3);
    assert(read_file(argv[1],expected,sizeof(expected)) == sizeof(expected));
    const size_t length = read_file(argv[2],packed,sizeof(packed));
    assert(length < sizeof(expected));
    assert(decode_boot_splash(packed,length,actual,sizeof(actual)));
    assert(memcmp(expected,actual,sizeof(actual)) == 0);
    assert(!decode_boot_splash(packed,length-1,actual,sizeof(actual)));
    assert(!decode_boot_splash(packed,length-2,actual,sizeof(actual)));
    assert(!decode_boot_splash(packed,length,actual,sizeof(actual)-1));
    packed[0] = 0;
    assert(!decode_boot_splash(packed,length,actual,sizeof(actual)));
}
"""

with tempfile.TemporaryDirectory(prefix="boot-splash-") as directory:
    work = Path(directory)
    packed = work / "loading_4bpp.rle"
    subprocess.run([sys.executable, root / "tools/pack_boot_splash.py", raw, packed], check=True)
    if len(sys.argv) > 1:
        assert Path(sys.argv[1]).read_bytes() == packed.read_bytes()
    test = work / "splash.c"
    test.write_text("#include <assert.h>\n#include <stdbool.h>\n#include <stdint.h>\n"
                    "#include <stdio.h>\n#include <string.h>\n" + decoder + harness)
    app = work / "splash"
    subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined",
                    test, "-o", app], check=True)
    subprocess.run([app, raw, packed], check=True)
print("PASS: exact splash pixels, truncated input, invalid runs, and output bounds")
