#!/bin/sh
#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#
# Populate a Raspberry Pi 4B FAT32 boot partition with everything
# eastra needs:
#
#   scripts/raspi4b_sdcard.sh <boot-dir> [build-dir]
#
# <boot-dir>  mount point of the card's FAT32 boot partition (or any
#             plain directory, e.g. for an image file).
# [build-dir] eastra build tree containing kernel8.img
#             (default: build/raspi4b).
#
# The script never formats or partitions anything; the card must
# already have a FAT32 partition (one is enough, no rootfs needed).
# The VideoCore firmware blobs are downloaded from the official
# raspberrypi/firmware repository when missing.

set -eu

SCRIPT_DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)

if [ $# -lt 1 ] || [ $# -gt 2 ]; then
    echo "usage: $0 <boot-dir> [build-dir]" >&2
    exit 1
fi

BOOT_DIR=$1
BUILD_DIR=${2:-build/raspi4b}
KERNEL=$BUILD_DIR/kernel8.img

if [ ! -d "$BOOT_DIR" ] || [ ! -w "$BOOT_DIR" ]; then
    echo "error: '$BOOT_DIR' is not a writable directory" >&2
    exit 1
fi
if [ ! -f "$KERNEL" ]; then
    echo "error: '$KERNEL' not found -- build first:" >&2
    echo "  cmake -B $BUILD_DIR -DBOARD=raspi4b && cmake --build $BUILD_DIR" >&2
    exit 1
fi

FIRMWARE_URL=https://raw.githubusercontent.com/raspberrypi/firmware/master/boot

for f in bootcode.bin start4.elf fixup4.dat; do
    if [ -f "$BOOT_DIR/$f" ]; then
        echo "== $f already present"
        continue
    fi
    echo "== downloading $f"
    curl -fsSL --retry 3 -o "$BOOT_DIR/$f" "$FIRMWARE_URL/$f"
done

echo "== copying kernel8.img"
cp "$KERNEL" "$BOOT_DIR/kernel8.img"

echo "== copying config.txt"
cp "$SCRIPT_DIR/../boards/raspi4b/config.txt" "$BOOT_DIR/config.txt"

echo "== done: '$BOOT_DIR' is ready to boot"
