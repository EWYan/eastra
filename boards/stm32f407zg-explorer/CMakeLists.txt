#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#
eas_library(eas_board
    SOURCES
        system.c
        main.c
    CONFIG BOARD_STM32F407ZG_EXPLORER
)
target_include_directories(eas_board PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# Flash target: SWD via an ST-Link probe and OpenOCD.  'program'
# writes the ELF and verifies it.  The trailing sequence must not
# rely on the boot strap: the F407-compatible aftermarket part on
# this board vectors into the system bootloader on every warm
# reset regardless of BOOT0, so 'reset' alone parks the core in
# the ROM loader.  'reset halt' + 'resume' at the flash reset
# vector (read live from 0x08000004, Thumb bit masked) jumps
# straight into the firmware instead.
find_program(EAS_OPENOCD_PROGRAM openocd)
if(EAS_OPENOCD_PROGRAM)
    add_custom_target(flash
        COMMAND ${EAS_OPENOCD_PROGRAM}
                -f interface/stlink.cfg -f target/stm32f4x.cfg
                -c "program ${EAS_ELF_TARGET} verify"
                -c "reset halt"
                -c "resume [expr {[mrw 0x08000004] & ~1}]"
                -c "shutdown"
        DEPENDS ${EAS_ELF_TARGET}
        WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
        USES_TERMINAL
        # The resume command embeds an unquoted '&' inside brackets;
        # without VERBATIM /bin/sh splits the argument at the '&'
        # ("~1]: not found", openocd gets a truncated command).
        VERBATIM
    )
endif()
