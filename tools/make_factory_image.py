#!/usr/bin/env python3
"""One-file factory image for one board, to be flashed at 0x0.

    python3 tools/make_factory_image.py <version> <env> <bin-dir>

Puts the bootloader, partition table, boot_app0 and firmware at the offsets the
web flasher uses. Gaps are 0xFF (erased flash), so saved settings start blank.
"""

import os
import sys

from make_web_manifest import BOARDS


def main():
    version, env, bin_dir = sys.argv[1:4]
    offsets = {
        "-bootloader": BOARDS[env][2],
        "-partitions": 0x8000,
        "-boot_app0": 0xE000,
        "": 0x10000,
    }
    image = bytearray()
    for suffix, offset in offsets.items():
        with open(os.path.join(bin_dir, f"finagotchi-{env}-{version}{suffix}.bin"), "rb") as f:
            data = f.read()
        if len(image) > offset:
            sys.exit(f"{env}: part before 0x{offset:x} is too big")
        image += b"\xff" * (offset - len(image)) + data
    out = os.path.join(bin_dir, f"finagotchi-{env}-{version}-factory.bin")
    with open(out, "wb") as f:
        f.write(image)
    print(f"{out}: {len(image)} bytes, flash at 0x0")


if __name__ == "__main__":
    main()
