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
# writes the ELF, verifies it, then resets the core to run it.
find_program(EAS_OPENOCD_PROGRAM openocd)
if(EAS_OPENOCD_PROGRAM)
    add_custom_target(flash
        COMMAND ${EAS_OPENOCD_PROGRAM}
                -f interface/stlink.cfg -f target/stm32f4x.cfg
                -c "program ${EAS_ELF_TARGET} verify reset exit"
        DEPENDS ${EAS_ELF_TARGET}
        WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
        USES_TERMINAL
    )
endif()
