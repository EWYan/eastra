#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#
eas_library(eas_board
    SOURCES
        system.c
        main.c
    CONFIG BOARD_QEMU_RASPI4B
)
target_include_directories(eas_board PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# QEMU launch target.  The raspi4b machine requires 4 CPUs and 2 GiB
# RAM; QEMU loads the ELF at its linked address (0x0) and starts
# CPU0 at the entry point.
find_program(EAS_QEMU_PROGRAM qemu-system-aarch64 HINTS /opt/qemu-10/bin)
if(EAS_QEMU_PROGRAM)
    add_custom_target(qemu
        COMMAND ${EAS_QEMU_PROGRAM} -machine raspi4b -cpu cortex-a72
                -kernel ${EAS_ELF_TARGET} -m 2G -nographic -smp 4
        WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
        USES_TERMINAL
    )
endif()
