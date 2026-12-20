#!/usr/bin/env python3
"""ESP Web Tools manifest for one hardware env (USB flashing from the site).

    python3 tools/make_web_manifest.py <version> <repo> <tag> <env> <out.json>
"""

import json
import sys

# Per board: display name, ESP Web Tools chip family, second-stage
# bootloader offset (0x0 on the S3, 0x2000 on the C5).
BOARDS = {
    "esp32-s3": ("Finagotchi ESP32-S3", "ESP32-S3", 0x0),
    "pcb-v1": ("Finagotchi V1", "ESP32-S3", 0x0),
    "pcb-v23": ("Finagotchi V2.3", "ESP32-C5", 0x2000),
}


def main():
    version, repo, tag, env, out = sys.argv[1:6]
    board_name, chip_family, bootloader_offset = BOARDS[env]
    offsets = {
        "bootloader": bootloader_offset,
        "partitions": 0x8000,
        "boot_app0": 0xE000,
        "firmware": 0x10000,
    }
    parts = []
    for part, offset in offsets.items():
        suffix = "" if part == "firmware" else f"-{part}"
        filename = f"finagotchi-{env}-{version}{suffix}.bin"
        parts.append({
            "path": f"https://github.com/{repo}/releases/download/{tag}/{filename}",
            "offset": offset,
        })
    manifest = {
        "name": board_name,
        "version": version,
        "new_install_prompt_erase": True,
        "new_install_improv_wait_time": 0,
        "builds": [{"chipFamily": chip_family, "parts": parts}],
    }
    with open(out, "w") as f:
        json.dump(manifest, f, indent=2)
        f.write("\n")


if __name__ == "__main__":
    main()
