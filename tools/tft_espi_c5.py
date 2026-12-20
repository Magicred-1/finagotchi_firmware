"""PlatformIO pre-script: teach TFT_eSPI 2.5.43 about the ESP32-C5.

TFT_eSPI has no ESP32-C5 branch, so a C5 build falls through to the original
ESP32 code (VSPI, SPI_MOSI_DLEN_REG, ...) and fails. The C5 has the same
GP-SPI2 block and GPIO register layout as the C3, so this script makes the
library take its C3 path on a C5 too, by widening each C3 check in the copy
PlatformIO installed under .pio/libdeps/<env>/TFT_eSPI.

PlatformIO installs lib_deps before it runs pre-scripts, so the copy is there.
The patch is idempotent (marker comment) and only touches that env's copy.
Used by [env:pcb-v23] only.
"""

import os
import re

Import("env")  # noqa: F821  (provided by PlatformIO)

MARKER = "/* finagotchi: ESP32-C5 uses the C3 path */"
FILES = (
    "TFT_eSPI.h",
    "TFT_eSPI.cpp",
    os.path.join("Processors", "TFT_eSPI_ESP32_C3.h"),
    os.path.join("Processors", "TFT_eSPI_ESP32_C3.c"),
)

lib = os.path.join(env.subst("$PROJECT_LIBDEPS_DIR"), env.subst("$PIOENV"), "TFT_eSPI")  # noqa: F821

if not os.path.isdir(lib):
    print("tft_espi_c5: TFT_eSPI not installed yet; build once more after it installs")
else:
    for rel in FILES:
        path = os.path.join(lib, rel)
        with open(path, encoding="utf-8") as fh:
            src = fh.read()
        if MARKER in src:
            continue
        out = src.replace(
            "defined(CONFIG_IDF_TARGET_ESP32C3)",
            "(defined(CONFIG_IDF_TARGET_ESP32C3) || defined(CONFIG_IDF_TARGET_ESP32C5))",
        )
        out = re.sub(
            r"#if CONFIG_IDF_TARGET_ESP32C3\b",
            "#if (CONFIG_IDF_TARGET_ESP32C3 || CONFIG_IDF_TARGET_ESP32C5)",
            out,
        )
        with open(path, "w", encoding="utf-8") as fh:
            fh.write(MARKER + "\n" + out)
        print("tft_espi_c5: patched " + rel)
