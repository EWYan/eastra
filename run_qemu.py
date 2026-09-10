#!/usr/bin/env python3
#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#
# Build and run QEMU for the given board (replacement for the former
# run_qemu.sh; works on Linux, Windows and macOS hosts).
#
# Wipes the board's build directory (build/<board with / -> _>),
# reconfigures with CMake/Ninja, builds the image, and boots it via
# the board's generated 'qemu' target.
#
# Usage:
#   python3 run_qemu.py <board>
#
# Exit code: 0 on success, 1 on failure (unknown board, build error,
# QEMU exited non-zero).

import subprocess
import sys
import shutil
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent

# Shorthand aliases (without the qemu/ prefix).
BOARD_ALIASES = {
    "--arm64": "qemu/arm64",
    "--stm32": "qemu/b-l475",
    "--rv32": "qemu/riscv32",
    "--rv64": "qemu/riscv64",
    "--pi4b": "qemu/raspi4b",
    "--raspi4b": "raspi4b",
}

# Boards listed in the usage text (order matters).
USAGE_BOARDS = [
    ("qemu/arm64", "QEMU virt ARM64 (aarch64)"),
    ("qemu/b-l475", "QEMU b-l475e-iot01a (STM32L4x5, Cortex-M4)"),
    ("qemu/riscv32", "QEMU virt RISC-V 32-bit"),
    ("qemu/riscv64", "QEMU virt RISC-V 64-bit"),
    ("qemu/raspi4b", "QEMU raspi4b (BCM2711, Cortex-A72)"),
    ("raspi4b", "Raspberry Pi 4B (real hardware, QEMU smoke test)"),
]


def usage():
    print("Usage: run_qemu.py <board>")
    print()
    print("Build and run QEMU for the given board.")
    print()
    print("Boards:")
    for name, desc in USAGE_BOARDS:
        print(f"  {name:<15}  {desc}")
    print()
    print("Shorthand aliases (without the qemu/ prefix):")
    print("  --arm64         => qemu/arm64")
    print("  --stm32         => qemu/b-l475")
    print("  --rv32          => qemu/riscv32")
    print("  --rv64          => qemu/riscv64")
    print("  --pi4b          => qemu/raspi4b")
    print("  --raspi4b       => raspi4b")
    sys.exit(1)


def run(cmd):
    print(f"$ {' '.join(str(c) for c in cmd)}")
    subprocess.run([str(c) for c in cmd], cwd=REPO_ROOT, check=True)


def main():
    args = sys.argv[1:]
    if len(args) != 1:
        usage()

    board = BOARD_ALIASES.get(args[0], args[0])
    if not (board.startswith("qemu/") or board == "raspi4b"):
        usage()

    build_dir = REPO_ROOT / "build" / board.replace("/", "_")

    shutil.rmtree(build_dir, ignore_errors=True)
    run(["cmake", "-B", build_dir, f"-DBOARD={board}", "-GNinja"])
    run(["cmake", "--build", build_dir])
    run(["cmake", "--build", build_dir, "--target", "qemu"])


if __name__ == "__main__":
    try:
        main()
    except subprocess.CalledProcessError as e:
        cmd = " ".join(str(c) for c in e.cmd)
        sys.exit(f"run_qemu.py: command failed ({e.returncode}): {cmd}")
