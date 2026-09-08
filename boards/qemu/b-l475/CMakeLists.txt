#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#
eas_library(eas_board
    SOURCES
        system.c
        main.c
    CONFIG BOARD_QEMU_B_L475
)
target_include_directories(eas_board PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# QEMU launch target: the machine instantiates the STM32L4x5 SoC
# (Cortex-M4); -kernel loads the ELF and the core boots through the
# flash-aliased vector table.  -monitor none keeps stdio clean for
# the console UART.
find_program(EAS_QEMU_PROGRAM qemu-system-aarch64 HINTS /opt/qemu-10/bin)
if(EAS_QEMU_PROGRAM)
    add_custom_target(qemu
        COMMAND ${EAS_QEMU_PROGRAM} -machine b-l475e-iot01a -cpu cortex-m4
                -kernel ${EAS_ELF_TARGET} -nographic -monitor none
        WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
        USES_TERMINAL
    )
endif()
