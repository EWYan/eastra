#!/bin/bash
set -e

usage() {
    echo "Usage: $0 <board>"
    echo ""
    echo "Build and run QEMU for the given board."
    echo ""
    echo "Boards:"
    echo "  qemu/arm64      QEMU virt ARM64 (aarch64)"
    echo "  qemu/b-l475     QEMU b-l475e-iot01a (STM32L4x5, Cortex-M4)"
    echo "  qemu/riscv32    QEMU virt RISC-V 32-bit"
    echo "  qemu/riscv64    QEMU virt RISC-V 64-bit"
    echo "  qemu/raspi4b    QEMU raspi4b (BCM2711, Cortex-A72)"
    echo "  raspi4b         Raspberry Pi 4B (real hardware, QEMU smoke test)"
    echo ""
    echo "Shorthand aliases (without the qemu/ prefix):"
    echo "  --arm64         => qemu/arm64"
    echo "  --stm32         => qemu/b-l475"
    echo "  --rv32          => qemu/riscv32"
    echo "  --rv64          => qemu/riscv64"
    echo "  --pi4b          => qemu/raspi4b"
    echo "  --raspi4b       => raspi4b"
    exit 1
}

if [ $# -ne 1 ]; then
    usage
fi

case "$1" in
    --arm64)
        BOARD=qemu/arm64
        ;;
    --stm32)
        BOARD=qemu/b-l475
        ;;
    --rv32)
        BOARD=qemu/riscv32
        ;;
    --rv64)
        BOARD=qemu/riscv64
        ;;
    --pi4b)
        BOARD=qemu/raspi4b
        ;;
    --raspi4b)
        BOARD=raspi4b
        ;;
    qemu/*|raspi4b)
        BOARD=$1
        ;;
    *)
        usage
        ;;
esac

BUILD_DIR=build/$(echo "$BOARD" | tr '/' '_')

rm -rf "$BUILD_DIR"
cmake -B "$BUILD_DIR" -DBOARD="$BOARD" -GNinja
cmake --build "$BUILD_DIR"
cmake --build "$BUILD_DIR" --target qemu
