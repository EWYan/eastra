#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#
eas_library(eas_board
    SOURCES
        system.c
        main.c
    CONFIG BOARD_QEMU_ARM64
)
target_include_directories(eas_board PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# QEMU launch target.  Direct kernel boot: with no firmware image
# available the virt machine loads the ELF at its linked addresses and
# starts CPU0 at the entry point (EL1 when virtualization=off, the
# machine default).
find_program(EAS_QEMU_PROGRAM qemu-system-aarch64)
if(EAS_QEMU_PROGRAM)
    add_custom_target(qemu
        COMMAND ${EAS_QEMU_PROGRAM} -machine virt -cpu cortex-a53
                -kernel ${EAS_ELF_TARGET} -m 128M -nographic -smp 1
        WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
        USES_TERMINAL
    )
endif()
