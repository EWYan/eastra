#
# Copyright (c) 2026 eastra contributors
#

eas_library(eas_board
    SOURCES
        boot.S
        system.c
    CONFIGS
        BOARD_QEMU_RISCV64
        BOARD_QEMU_RISCV64
)
