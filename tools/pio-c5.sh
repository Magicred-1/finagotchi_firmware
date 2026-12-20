#!/bin/sh
# Run PlatformIO for the ESP32-C5 board (PCB V2.3) with its own core and
# build dirs. The pioarduino platform installs packages under the same names
# as the S3 platform, and PlatformIO wipes a shared build dir whenever the
# core dir changes, so the C5 never shares either with the S3 envs.
#
#   tools/pio-c5.sh run -e pcb-v23 -t upload
#   tools/pio-c5.sh device monitor -b 115200
#
# Needs PlatformIO running on Python 3.10+ (set PIO=/path/to/pio to choose).
set -e
cd "$(dirname "$0")/.."
export PLATFORMIO_CORE_DIR="${PLATFORMIO_CORE_DIR:-$HOME/.platformio-c5}"
export PLATFORMIO_BUILD_DIR="${PLATFORMIO_BUILD_DIR:-$PWD/.pio/build-c5}"
exec "${PIO:-pio}" "$@"
