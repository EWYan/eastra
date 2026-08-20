#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#

eas_library(eas_board
    SOURCES
        system.c
        main.c
    CONFIG BOARD_QEMU_RISCV64
)
target_include_directories(eas_board PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# QEMU launch target.  'cmake --build ... --target qemu' builds the
# ELF first (via the all dependency) then boots it under QEMU.
find_program(EAS_QEMU_PROGRAM qemu-system-riscv64)
if(EAS_QEMU_PROGRAM)
    add_custom_target(qemu
        COMMAND ${EAS_QEMU_PROGRAM} -machine virt -bios none
                -kernel ${EAS_ELF_TARGET} -m 128M -nographic -smp 1
                -netdev user,id=net0,hostfwd=tcp::9999-:9999
                -device e1000,netdev=net0
        WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
        USES_TERMINAL
    )
endif()
