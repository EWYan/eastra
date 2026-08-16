#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#
# Device-tree configuration generation.
#
# Compiles boards/<board>/board.dts with dtc and runs gen_dt.py to
# produce, in the build tree:
#
#   board.dtb                       compiled device tree
#   dt/<output>.c                   one generated config file per
#                                   driver template (drivers/**/*.dt.jinja2)
#   dt/include/dt_devices.h         externs + label/alias/chosen
#                                   instance macros
#
# The generated sources are collected into the eas_dt static library
# (registered for kernel linking only when it has at least one source,
# i.e. when some driver ships a template).  Boards without board.dts
# skip DT generation entirely.
#
# Driver-side inputs are tracked so edits re-trigger generation:
#   - boards/<board>/board.dts (and any dts it includes, via gcc -E)
#   - drivers/**/*.dt.jinja2 templates
#   - scripts/dt/gen_dt.py itself
#

find_program(EAS_DTC_PROGRAM dtc)

set(EAS_DT_SCRIPT ${EAS_ROOT}/scripts/dt/gen_dt.py)
set(EAS_BOARD_DTS ${EAS_BOARD_DIR}/board.dts)
set(EAS_DT_DIR ${CMAKE_BINARY_DIR}/dt)
# The public header (dt_devices.h) goes to the shared generated
# include dir alongside autoconf.h, so it rides the existing
# build/<board>/include search path (see flags.cmake) instead of a
# DT-private one.  Only the .c instances stay in dt/.
set(EAS_DT_INCLUDE_DIR ${EAS_GENERATED_DIR})
set(EAS_DT_DTB ${CMAKE_BINARY_DIR}/board.dtb)

# Boards' DT description is compiled and rendered through driver-
# side, self-declaring templates (*.dt.jinja2); the in-template
# {% set %} declarations carry compatible / output / prefix (see
# gen_dt.py).
file(GLOB_RECURSE EAS_DT_TEMPLATES ${EAS_ROOT}/drivers/*/*.dt.jinja2)

# Optional board init order (boards/<board>/init.yaml); "-" disables.
set(EAS_DT_INIT_YAML ${EAS_BOARD_DIR}/init.yaml)
if(NOT EXISTS ${EAS_DT_INIT_YAML})
    set(EAS_DT_INIT_YAML "-")
endif()

set(EAS_DT_GENERATED_SOURCES "")  # filled below when generation runs

if(EAS_DTC_PROGRAM AND EXISTS ${EAS_BOARD_DTS} AND EAS_DT_TEMPLATES)

    # dtc does not follow /include/ or include guards; preprocess with
    # gcc -E so .dtsi files and #defines work.  -MT/-MD gives us the
    # dependency file for incremental rebuilds.
    set(EAS_DT_DTS_PP ${CMAKE_BINARY_DIR}/board.dts.pp)
    set(EAS_DT_DEPFILE ${CMAKE_BINARY_DIR}/board.dts.d)

    # The list of outputs is only known after gen_dt.py runs (it comes
    # from the driver templates).  Two-step approach:
    #   stamp:  dtc + gen_dt.py, writes eas_dt_files.cmake listing outputs
    #   sources: read that list back at configure time if it exists
    set(EAS_DT_STAMP ${CMAKE_BINARY_DIR}/eas_dt.stamp)
    set(EAS_DT_FILES_CMAKE ${CMAKE_BINARY_DIR}/eas_dt_files.cmake)

    add_custom_command(
        OUTPUT ${EAS_DT_STAMP}
        COMMAND ${CMAKE_C_COMPILER} -E -P -x assembler-with-cpp
                -I ${EAS_BOARD_DIR} -I ${EAS_ROOT}/boards
                -MD -MT ${EAS_DT_STAMP} -MF ${EAS_DT_DEPFILE}
                -o ${EAS_DT_DTS_PP} ${EAS_BOARD_DTS}
        COMMAND ${EAS_DTC_PROGRAM} -I dts -O dtb
                -o ${EAS_DT_DTB} ${EAS_DT_DTS_PP}
        COMMAND ${Python3_EXECUTABLE} ${EAS_DT_SCRIPT}
                ${EAS_ROOT}/drivers ${EAS_DT_DTB}
                ${EAS_DT_DIR} ${EAS_DT_INCLUDE_DIR} ${EAS_BOARD_DTS}
                ${EAS_DT_FILES_CMAKE} ${EAS_DT_INIT_YAML}
        COMMAND ${CMAKE_COMMAND} -E touch ${EAS_DT_STAMP}
        DEPENDS ${EAS_BOARD_DTS} ${EAS_DT_TEMPLATES} ${EAS_DT_SCRIPT}
        COMMENT "DT: generating driver configuration from board.dts"
    )
    add_custom_target(eas_dt_stamp DEPENDS ${EAS_DT_STAMP})

    # The output list (eas_dt_files.cmake) is written by gen_dt.py, so
    # on the first configure it does not exist yet.  Run the pipeline
    # once here (mirroring kconfig.cmake's first-run execute_process)
    # so the eas_dt library below can be created with real sources.
    if(NOT EXISTS ${EAS_DT_FILES_CMAKE})
        execute_process(
            COMMAND ${CMAKE_C_COMPILER} -E -P -x assembler-with-cpp
                    -I ${EAS_BOARD_DIR} -I ${EAS_ROOT}/boards
                    -o ${EAS_DT_DTS_PP} ${EAS_BOARD_DTS}
            RESULT_VARIABLE _dt_pp_rc
        )
        if(_dt_pp_rc EQUAL 0)
            execute_process(
                COMMAND ${EAS_DTC_PROGRAM} -I dts -O dtb
                        -o ${EAS_DT_DTB} ${EAS_DT_DTS_PP}
                RESULT_VARIABLE _dt_dtc_rc
            )
        endif()
        if(_dt_pp_rc EQUAL 0 AND _dt_dtc_rc EQUAL 0)
            execute_process(
                COMMAND ${Python3_EXECUTABLE} ${EAS_DT_SCRIPT}
                        ${EAS_ROOT}/drivers ${EAS_DT_DTB}
                        ${EAS_DT_DIR} ${EAS_DT_INCLUDE_DIR} ${EAS_BOARD_DTS}
                        ${EAS_DT_FILES_CMAKE} ${EAS_DT_INIT_YAML}
                RESULT_VARIABLE _dt_gen_rc
            )
        endif()
        if(NOT (_dt_pp_rc EQUAL 0 AND _dt_dtc_rc EQUAL 0 AND _dt_gen_rc EQUAL 0))
            message(FATAL_ERROR "device-tree generation failed")
        endif()
    endif()

    # gen_dt.py also writes the output list; the first-configure
    # bootstrap above guarantees it exists by this point.
    include(${EAS_DT_FILES_CMAKE})

    add_library(eas_dt STATIC ${EAS_DT_GENERATED_SOURCES})
    target_link_libraries(eas_dt PUBLIC eas_include_flags eas_compile_flags)
    # Each generated file includes driver-private headers (e.g.
    # uart_16550_prv.h) -- but only from its own declaring driver's
    # directory.  Scope the include path per source file (not the
    # whole target) so one driver's private headers are never
    # reachable from another driver's generated code.
    foreach(entry ${EAS_DT_FILE_DECL_DIRS})
        string(REGEX REPLACE "\\|.*$" "" _src "${entry}")
        string(REGEX REPLACE "^[^\\|]*\\|" "" _dir "${entry}")
        set_source_files_properties(${_src} PROPERTIES
            INCLUDE_DIRECTORIES "${_dir}"
        )
    endforeach()
    add_dependencies(eas_dt eas_kconfig eas_dt_stamp)
    set_property(GLOBAL APPEND PROPERTY EAS_KERNEL_LIBS eas_dt)

    # dt_devices.h lives in the shared generated include dir that
    # eas_include_flags already exports; make sure it exists before
    # anything that consumes that dir compiles (same pattern as the
    # eas_kconfig dependency in flags.cmake).
    add_dependencies(eas_include_flags eas_dt_stamp)

else()
    if(EXISTS ${EAS_BOARD_DTS} AND NOT EAS_DTC_PROGRAM)
        message(WARNING "board.dts found but dtc is not installed; "
                        "DT generation skipped")
    endif()
endif()
