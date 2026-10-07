#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#
eas_library(eas_board
    SOURCES
        system.c
        main.c
    CONFIG BOARD_NRF5340DK
)
target_include_directories(eas_board PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# Flash target: the DK's onboard J-Link OB debugs the application
# core ("nrf5340_xxaa_app") over SWD.  Tool preference: nrfjprog
# (the Nordic CLI), the SEGGER J-Link commander (JLink.exe from the
# default Windows install tree, JLinkExe elsewhere), then pyocd.
find_program(EAS_NRFJPROG nrfjprog)
find_program(EAS_PYOCD pyocd)
if(CMAKE_HOST_WIN32)
    set(EAS_JLINK_EXE JLink.exe)
    file(GLOB EAS_JLINK_DIRS "C:/Program Files/SEGGER/JLink*")
else()
    set(EAS_JLINK_EXE JLinkExe)
    set(EAS_JLINK_DIRS "")
endif()
find_program(EAS_JLINK ${EAS_JLINK_EXE} HINTS ${EAS_JLINK_DIRS})

if(EAS_NRFJPROG)
    add_custom_target(flash
        COMMAND ${EAS_NRFJPROG} --program $<TARGET_FILE:${EAS_ELF_TARGET}>
                -f nrf5340_xxaa_app --sectorerase
        COMMAND ${EAS_NRFJPROG} --reset -f nrf5340_xxaa_app
        DEPENDS ${EAS_ELF_TARGET}
        WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
        COMMENT "Flashing via nrfjprog"
    )
elseif(EAS_JLINK)
    # Commander script: program the ELF (its load addresses carry
    # the flash/RAM placement), reset, run, quit.
    set(EAS_JLINK_CMD ${CMAKE_CURRENT_BINARY_DIR}/flash.jlink)
    file(GENERATE OUTPUT ${EAS_JLINK_CMD} CONTENT
        "loadfile $<TARGET_FILE:${EAS_ELF_TARGET}>\nr\ng\nqc\n")
    add_custom_target(flash
        COMMAND ${EAS_JLINK} -device nrf5340_xxaa_app -if swd -speed 4000
                -autoconnect 1 -NoGui 1 -ExitOnError 1
                -CommandFile ${EAS_JLINK_CMD}
        DEPENDS ${EAS_ELF_TARGET}
        WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
        COMMENT "Flashing via SEGGER J-Link"
    )
elseif(EAS_PYOCD)
    add_custom_target(flash
        COMMAND ${EAS_PYOCD} flash -t nrf5340_xxaa_app $<TARGET_FILE:${EAS_ELF_TARGET}>
        COMMAND ${EAS_PYOCD} reset -t nrf5340_xxaa_app
        DEPENDS ${EAS_ELF_TARGET}
        WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
        COMMENT "Flashing via pyocd"
    )
else()
    # Keep the target name defined so `--target flash` fails with
    # the reason instead of an unknown-target error.
    add_custom_target(flash
        COMMAND ${CMAKE_COMMAND} -E echo
            "nrf5340dk: no flash tool found -- install the nRF Command Line Tools (nrfjprog), the SEGGER J-Link software pack, or run 'pip install pyocd'"
        COMMAND ${CMAKE_COMMAND} -E false
    )
endif()
