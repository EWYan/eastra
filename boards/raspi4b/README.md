# Raspberry Pi 4B (real hardware)

Bare-metal eastra port for the Raspberry Pi 4 Model B, sharing the
`soc/raspi4b_arm64` SoC layer with `boards/qemu/raspi4b`.

## Build

    cmake -B build/raspi4b -DBOARD=raspi4b
    cmake --build build/raspi4b

Artifacts: `build/raspi4b/eastra.elf` and the SD-card image
`kernel8.img` (linked at 0x80000 where the VideoCore firmware loads it).

## SD card

The card needs a single FAT32 partition (no rootfs).  The firmware
blobs (`bootcode.bin`, `start4.elf`, `fixup4.dat`) are downloaded on
first use:

    scripts/raspi4b_sdcard.sh /media/$USER/bootfs build/raspi4b

Manual equivalent: copy `kernel8.img` (from the build tree) and
`boards/raspi4b/config.txt` next to the three firmware blobs.

`config.txt` selects the PL011 as primary UART (`enable_uart=1`,
`dtoverlay=disable-bt`), which fixes its clock at 48 MHz as expected
by `board.dts`.

## Serial console

115200 8N1 on GPIO14 (TXD, header pin 8) / GPIO15 (RXD, header pin 10)
plus any GND pin, via a 3.3 V USB-TTL adapter.  The board muxes the
pins to ALT0 itself at boot.

## Smoke test without hardware

The QEMU `raspi4b` machine loads the ELF at its linked address just
like the firmware does, so the very same image can be booted under
QEMU first:

    cmake --build build/raspi4b --target qemu
