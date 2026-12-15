#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Create the onboarding NVS image for an explicitly erased Pico."""

import argparse
import hashlib
import os
from pathlib import Path
import shlex
import subprocess
import sys
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[1]
SEED = "key,type,encoding,value\nif_install,namespace,,\nIFINK_SETUP_V1,data,u8,1\n"
MARKER = b"IFINK_SETUP_V1\0"


def usb_flash_args(bundle: Path, image: Path) -> None:
    args = bundle / "flash_args"
    if image.resolve().parent != args.resolve().parent or image.name != "first-setup-nvs-v1.bin":
        raise ValueError("The USB seed must be named first-setup-nvs-v1.bin and live beside flash_args")
    options = args.read_text()
    parts = [shlex.split(line) for line in options.splitlines() if line.lstrip().startswith("0x")]
    if len(parts) != 4 or any(len(part) != 2 for part in parts):
        raise ValueError("Expected the four-part Pico USB bundle")
    offsets = {int(offset,16): name for offset,name in parts}
    if set(offsets) != {0,0x8000,0x10000,0xd10000}:
        raise ValueError("Unsupported Pico flash layout")
    firmware = bundle / offsets[0x10000]
    if MARKER not in firmware.read_bytes():
        raise ValueError("The USB bundle firmware lacks first-time setup")
    (bundle / "first-install-flash_args").write_text(options.rstrip()+"\n0x9000 first-setup-nvs-v1.bin\n")


def main():
    default_sdk = Path(os.environ.get("IDF_PATH") or ROOT.parent / ".tools/esp-idf")
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--idf-path", type=Path, default=default_sdk)
    parser.add_argument("--usb-bundle", type=Path, help="Also stage flash arguments for an already erased device")
    args = parser.parse_args()
    generator = args.idf_path / "components/nvs_flash/nvs_partition_generator/nvs_partition_gen.py"
    if not generator.is_file():
        parser.error(f"ESP-IDF NVS generator not found: {generator}")
    with TemporaryDirectory() as folder:
        csv = Path(folder) / "first_setup.csv"
        csv.write_text(SEED)
        image = Path(folder) / "first-setup-nvs-v1.bin"
        subprocess.run([sys.executable,str(generator),"generate",str(csv),str(image),"0x5000"],check=True)
        data = image.read_bytes()
        if len(data) != 0x5000:
            raise ValueError("Pico first-install NVS must be exactly 0x5000 bytes")
        args.output.parent.mkdir(parents=True, exist_ok=True)
        args.output.write_bytes(data)
    if args.usb_bundle:
        usb_flash_args(args.usb_bundle,args.output)
    print(f"{hashlib.sha256(data).hexdigest()}  {args.output}")


if __name__ == "__main__":
    main()
