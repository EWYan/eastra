#!/usr/bin/env python3
#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#
# Build and run the given board (replacement for the former
# run_qemu.sh and run_qemu.py; works on Linux, Windows and macOS
# hosts).
#
# The build lives in build/<board with / -> _>.  Three actions can be
# selected individually or combined:
#
#   --full    full rebuild: wipe the build directory first, then
#             configure and build from scratch
#   --build   incremental build: (re)configure and build without
#             wiping, so only changed inputs rebuild
#   --run     run the image: boot it under QEMU (qemu/ boards and
#             the raspi4b smoke target) or flash it on the hardware
#             board via OpenOCD (everything else)
#
# With no options the image is just built (--build); pass --run to
# boot/flash it.
#
# Usage:
#   python3 run_board.py [--full] [--build] [--run]
#                        [--app <dir> [<dir> ...]] <board>
#
# --app selects what to build on top of the board: an app directory
# (e.g. a sample, whose prj.conf is merged over the board defconfig)
# or a .config fragment file -- see the APPS documentation in
# cmake/apps.cmake.  One --app takes several values (space or
# comma separated), and --app may repeat; later entries win.
# "--app ''" clears apps cached from an earlier configure.
#
# Exit code: 0 on success, 1 on failure (unknown board, build error,
# QEMU/flash exited non-zero).

import re
import subprocess
import sys
import shutil
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent

# Action options; they may be combined and default to build.
OPTIONS = ("--full", "--build", "--run")

# Shorthand aliases (without the qemu/ prefix).
BOARD_ALIASES = {
    "--qemu_arm64": "qemu/arm64",
    "--qemu_stm32": "qemu/b-l475",
    "--qemu_rv32": "qemu/riscv32",
    "--qemu_rv64": "qemu/riscv64",
    "--qemu_pi4b": "qemu/raspi4b",
    "--raspi4b": "raspi4b",
    "--stm32": "stm32f407zg-explorer",
}

# Boards listed in the usage text (order matters).
USAGE_BOARDS = [
    ("qemu/arm64", "QEMU virt ARM64 (aarch64)"),
    ("qemu/b-l475", "QEMU b-l475e-iot01a (STM32L4x5, Cortex-M4)"),
    ("qemu/riscv32", "QEMU virt RISC-V 32-bit"),
    ("qemu/riscv64", "QEMU virt RISC-V 64-bit"),
    ("qemu/raspi4b", "QEMU raspi4b (BCM2711, Cortex-A72)"),
    ("raspi4b", "Raspberry Pi 4B (real hardware, QEMU smoke test)"),
    ("stm32f407zg-explorer", "STM32F407ZG-Explorer (Cortex-M4)"),
    ("nrf5340dk", "Nordic nRF5340 DK, app core (Cortex-M33)"),
]

# Where a --app value list ends: options and board names.  Without
# this, the board following an --app list would be swallowed by it.
KNOWN_BOARDS = {name for name, _ in USAGE_BOARDS}


def usage():
    print("Usage: run_board.py [--full] [--build] [--run] "
          "[--app <dir> ...] <board>")
    print()
    print("Build the given board (QEMU boot or hardware flash needs --run).")
    print()
    print("Options (combine freely; default: --build):")
    print("  --full    full rebuild: wipe build/<board> first")
    print("  --build   incremental build (configure is idempotent)")
    print("  --run     flash & run on hardware / boot under QEMU")
    print("  --app <dir> [<dir> ...]")
    print("            app(s) to build on top of the board: sample")
    print("            directories (their prj.conf merges over the")
    print("            board defconfig) or .config fragment files.")
    print("            Separate with spaces or commas, repeat --app")
    print("            freely; later ones win.  An empty value")
    print("            (--app '') clears cached ones.")
    print()
    print("Boards:")
    for name, desc in USAGE_BOARDS:
        print(f"  {name:<15}  {desc}")
    print()
    print("Shorthand aliases (without the qemu/ prefix):")
    print("  --qemu_arm64         => qemu/arm64")
    print("  --qemu_stm32         => qemu/b-l475")
    print("  --qemu_rv32          => qemu/riscv32")
    print("  --qemu_rv64          => qemu/riscv64")
    print("  --qemu_pi4b          => qemu/raspi4b")
    print("  --raspi4b       => raspi4b")
    print("  --stm32       => stm32f407zg-explorer")
    sys.exit(1)


def run(cmd):
    print(f"$ {' '.join(str(c) for c in cmd)}")
    subprocess.run([str(c) for c in cmd], cwd=REPO_ROOT, check=True)


def main():
    args = sys.argv[1:]

    opts = []
    apps = []    # --app values, in order (a bare "" clears so far)
    rest = []
    i = 0
    while i < len(args):
        a = args[i]
        i += 1
        if a in OPTIONS:
            opts.append(a)
        elif a == "--app":
            # One --app may carry several values (space or comma
            # separated); the list ends at the next option or board
            # name, which then parses as itself.
            n = 0
            while (i < len(args) and not args[i].startswith("-")
                   and args[i] not in KNOWN_BOARDS):
                v = args[i]
                i += 1
                n += 1
                if v == "":
                    apps.clear()
                else:
                    apps.extend(p for p in re.split("[,;]", v) if p)
            if not n:
                usage()
        else:
            # Board tokens: --xxx shorthands resolve through
            # BOARD_ALIASES; anything else is taken as a board name
            # (unknown --options fail the startswith('--') guard
            # below).
            rest.append(BOARD_ALIASES.get(a, a))

    if len(rest) != 1 or any(a.startswith("--") for a in rest):
        usage()

    if not opts:
        opts = ["--build"]

    board = rest[0]
    if not (board.startswith("qemu/") or board == "raspi4b"
            or board == "stm32f407zg-explorer" or board == "nrf5340dk"):
        usage()

    build_dir = REPO_ROOT / "build" / board.replace("/", "_")

    if "--full" in opts or "--build" in opts:
        if "--full" in opts:
            shutil.rmtree(build_dir, ignore_errors=True)
        cmd = ["cmake", "-B", build_dir, f"-DBOARD={board}", "-GNinja"]
        if apps:
            # Absolute paths (against this repo) so the value does not
            # depend on the caller's cwd; "" entries clear fragments
            # cached in the build tree.
            apps = [str((REPO_ROOT / c).resolve()) if c else "" for c in apps]
            cmd.append(f"-DAPPS={';'.join(apps)}")
        run(cmd)
        run(["cmake", "--build", build_dir])

    if "--run" in opts:
        if not (build_dir / "build.ninja").exists():
            sys.exit(f"run_board.py: {build_dir} is not configured; "
                     "run with --build (or --full) first")
        if board.startswith("qemu/") or board == "raspi4b":
            run(["cmake", "--build", build_dir, "--target", "qemu"])
        else:
            run(["cmake", "--build", build_dir, "--target", "flash"])


if __name__ == "__main__":
    try:
        main()
    except subprocess.CalledProcessError as e:
        cmd = " ".join(str(c) for c in e.cmd)
        sys.exit(f"run_board.py: command failed ({e.returncode}): {cmd}")
