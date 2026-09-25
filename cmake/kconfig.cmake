#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#
# Kconfig integration for the eastra build.
#
# Runs kconfiglib against the root Kconfig and produces, in the build
# tree:
#
#   .config                        full configuration
#   include/generated/autoconf.h   CONFIG_* macros for the compiler
#   eas_kconfig.cmake              CONFIG_* as CMake vars
#
# Inputs:
#   BOARD      board name (cache var or environment)
#   ARCH       arch directory (set by boards/<board>/board.cmake)
#   DOTCONFIG  path to a user-supplied .config (defaults to the build
#              tree's .config if it exists, else the board defconfig)
#   APPS       optional list of app locations selecting what to build
#              on top of the board's hardware config: each entry is a
#              directory (its prj.conf is merged, e.g. a sample's
#              self-enable) or a .config fragment file directly.
#              Later entries win:
#              -DAPPS="samples/audio;samples/blink".  The build tree's
#              .config stays the working copy, but every regeneration
#              re-applies the fragments -- values they set are pinned
#              over menuconfig edits.

find_package(Python3 REQUIRED COMPONENTS Interpreter)

set(EAS_BOARD_DIR ${EAS_ROOT}/boards/${BOARD})
if(NOT EXISTS ${EAS_BOARD_DIR})
    message(FATAL_ERROR
        "Unknown board '${BOARD}'.\n"
        "Select one under boards/ with: cmake -DBOARD=<board> .. (or make BOARD=<board>)")
endif()

# The board declares its arch directory (boards/<board>/board.cmake,
# included by the top-level CMakeLists.txt before this file).  ARCH is
# needed both as a CMake variable (add_subdirectory, include paths) and
# as an environment variable: the root Kconfig expands $(ARCH) in its
# osource lines, and kconfiglib resolves that from os.environ at parse
# time -- it cannot read a Kconfig symbol that the board's own Kconfig
# selects, because the arch source path must be known *before* the
# board Kconfig is parsed.
if(NOT ARCH)
    message(FATAL_ERROR
        "ARCH is not set.  boards/${BOARD}/board.cmake must set ARCH.")
endif()
set(ENV{ARCH} ${ARCH})

# SOC is optional in the same way ARCH is: a board's board.cmake sets
# it so the root Kconfig can osource "soc/$(SOC)/Kconfig".  Host-side
# builds (test/host) set neither BOARD nor SOC.
if(SOC)
    set(ENV{SOC} ${SOC})
endif()

set(EAS_GENERATED_DIR ${CMAKE_BINARY_DIR}/include/generated)
set(EAS_AUTOCONF_H    ${EAS_GENERATED_DIR}/autoconf.h)
set(EAS_KCONFIG_CMAKE ${CMAKE_BINARY_DIR}/eas_kconfig.cmake)
set(EAS_DEFCONFIG     ${EAS_BOARD_DIR}/defconfig)
set(EAS_DOTCONFIG     ${CMAKE_BINARY_DIR}/.config)

# Decide which .config to seed kconfiglib with on the *first* configure
# run (handled by execute_process below).  For subsequent ninja-driven
# runs the custom command always reads EAS_DOTCONFIG (the build tree's
# .config), which is where menuconfig/defconfig write their output.
if(NOT DOTCONFIG)
    if(EXISTS ${EAS_DOTCONFIG})
        set(DOTCONFIG ${EAS_DOTCONFIG})
    elseif(EXISTS ${EAS_DEFCONFIG})
        set(DOTCONFIG ${EAS_DEFCONFIG})
    else()
        set(DOTCONFIG "")
    endif()
endif()

# kconfiglib driver script ---------------------------------------------

# Resolve APPS entries (relative paths are taken against the
# caller's source directory) and fail early on a typo instead of
# silently building without the app config.  An entry is a directory
# (its prj.conf is used) or a fragment file itself.  Two lists go
# out: EAS_APPS holds the entries themselves -- the top-level
# CMakeLists adds directory entries to the build -- while
# EAS_APP_CONF holds the .config fragments they contribute.
set(EAS_APPS "")
set(EAS_APP_CONF "")
foreach(_eas_app ${APPS})
    get_filename_component(_eas_app "${_eas_app}" ABSOLUTE)
    if(IS_DIRECTORY "${_eas_app}")
        set(_eas_fragment "${_eas_app}/prj.conf")
    else()
        set(_eas_fragment "${_eas_app}")
    endif()
    if(NOT EXISTS ${_eas_fragment})
        message(FATAL_ERROR
            "APPS entry has no ${_eas_fragment}")
    endif()
    list(APPEND EAS_APPS ${_eas_app})
    list(APPEND EAS_APP_CONF ${_eas_fragment})
endforeach()

set(EAS_KCONFIG_SCRIPT ${EAS_ROOT}/scripts/kconfig/run_kconfig.py)

# Track every Kconfig file so that edits re-trigger generation.
# Match both "Kconfig" and "Kconfig.*" (e.g. Kconfig.clint,
# Kconfig.defconfig, Kconfig.uart_16550) at any depth.
file(GLOB_RECURSE EAS_KCONFIG_FILES
    ${EAS_ROOT}/Kconfig
    ${EAS_ROOT}/*/Kconfig
    ${EAS_ROOT}/*/*/Kconfig
    ${EAS_ROOT}/*/*/*/Kconfig
    ${EAS_ROOT}/Kconfig.*
    ${EAS_ROOT}/*/Kconfig.*
    ${EAS_ROOT}/*/*/Kconfig.*
    ${EAS_ROOT}/*/*/*/Kconfig.*
)

add_custom_command(
    OUTPUT ${EAS_AUTOCONF_H} ${EAS_KCONFIG_CMAKE}
    # The command always reads EAS_DOTCONFIG (the build tree's .config)
    # as input -- not the seed DOTCONFIG (which may be the defconfig).
    # This way menuconfig/defconfig edits to .config are picked up.
    # The APPS fragments are merged on top every time, so they pin
    # their symbols over menuconfig edits.
    COMMAND ${Python3_EXECUTABLE} ${EAS_KCONFIG_SCRIPT}
            ${EAS_ROOT} ${BOARD} ${ARCH} ${SOC}
            ${EAS_ROOT}/Kconfig
            ${EAS_DOTCONFIG}
            ${EAS_DOTCONFIG}
            ${EAS_AUTOCONF_H}
            ${EAS_KCONFIG_CMAKE}
            ${EAS_APP_CONF}
            -- ${EAS_APPS}
    DEPENDS ${EAS_KCONFIG_FILES} ${EAS_KCONFIG_SCRIPT} ${EAS_DOTCONFIG}
            ${EAS_APP_CONF}
    COMMENT "Kconfig: generating autoconf.h"
)
add_custom_target(eas_kconfig DEPENDS ${EAS_AUTOCONF_H} ${EAS_KCONFIG_CMAKE})

if(NOT EXISTS ${EAS_AUTOCONF_H})
    # First configure run: generate now so the rest of the configure
    # step (include(), arch flags, linker script) sees the config.
    execute_process(
        COMMAND ${Python3_EXECUTABLE} ${EAS_KCONFIG_SCRIPT}
                ${EAS_ROOT} ${BOARD} ${ARCH} ${SOC}
                ${EAS_ROOT}/Kconfig
                ${DOTCONFIG}
                ${EAS_DOTCONFIG}
                ${EAS_AUTOCONF_H}
                ${EAS_KCONFIG_CMAKE}
                ${EAS_APP_CONF}
                -- ${EAS_APPS}
        RESULT_VARIABLE _kconfig_rc
    )
    if(NOT _kconfig_rc EQUAL 0)
        message(FATAL_ERROR "kconfiglib run failed")
    endif()
endif()

include(${EAS_KCONFIG_CMAKE})

# Architecture-specific compiler flags are derived from CONFIG_* in
# cmake/toolchains/<toolchain>/<arch>_arch.cmake (included by
# cmake/flags.cmake), not here -- Kconfig's job is to produce the
# configuration, not to assemble toolchain flags.
