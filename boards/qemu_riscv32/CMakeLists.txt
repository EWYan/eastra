#
# Copyright (c) 2026 eastra contributors
#

eas_library(eas_board
    SOURCES
        boot.S
        system.c
    CONFIG BOARD_QEMU_RISCV32
)
target_include_directories(eas_board PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${EAS_ROOT}/arch/${ARCH}/include
)

# QEMU launch target.  The Makefile's 'qemu' recipe runs 'make all'
# first, so eastra.elf is already built by the time this runs.
find_program(EAS_QEMU_PROGRAM qemu-system-riscv32)
if(EAS_QEMU_PROGRAM)
    add_custom_target(qemu
        COMMAND ${EAS_QEMU_PROGRAM} -machine virt -bios none
                -kernel eastra.elf -m 128M -nographic -smp 1
        WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
        USES_TERMINAL
    )
endif()
