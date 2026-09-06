#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#
eas_library(eas_board
    SOURCES
        system.c
        main.c
    CONFIG BOARD_RASPI4B
)
target_include_directories(eas_board PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# SD-card boot image: the VideoCore firmware loads kernel8.img at
# CONFIG_RAM_BASE (0x80000) and enters it there, so a flat binary
# copied from the ELF's load segments is exactly what the card needs.
# A custom target (not a POST_BUILD on the ELF) because the ELF is
# declared at the top level after this subdirectory is processed.
add_custom_target(kernel8 ALL
    COMMAND ${CMAKE_OBJCOPY} -O binary ${EAS_ELF_TARGET} kernel8.img
    WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
    DEPENDS ${EAS_ELF_TARGET}
    COMMENT "Generating kernel8.img"
)

# QEMU smoke-test target: the raspi4b machine loads the ELF at its
# linked address (0x80000) exactly like the firmware does, so the same
# image that lands on the SD card can be booted here first.  The board
# requires 4 CPUs and 2 GiB RAM.
#
# A TMP105 temperature sensor rides I2C bus 1 (BSC1) at address 0x48
# so the "i2c" shell command has a real slave to talk to.
find_program(EAS_QEMU_PROGRAM qemu-system-aarch64 HINTS /opt/qemu-10/bin)
if(EAS_QEMU_PROGRAM)
    add_custom_target(qemu
        COMMAND ${EAS_QEMU_PROGRAM} -machine raspi4b -cpu cortex-a72
                -kernel ${EAS_ELF_TARGET} -m 2G -nographic -smp 4
                -device tmp105,bus=i2c-bus.1,address=0x48
        WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
        USES_TERMINAL
    )
endif()
