#
# Copyright (c) 2026 eastra contributors
#
# Kconfig integration for the eastra build.
#
# Runs kconfiglib against the root Kconfig and produces, in the build
# tree:
#
#   .config                        full configuration
#   include/generated/autoconf.h   CONFIG_* macros for the compiler
#   eas_kconfig.cmake              CONFIG_* / CONFIG_ARCH as CMake vars
#
# Inputs:
#   BOARD      board name (cache var or environment)
#   ARCH       arch directory (set by boards/<board>/board.cmake)
#   DOTCONFIG  path to a user-supplied .config (defaults to the build
#              tree's .config if it exists, else the board defconfig)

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
        "ARCH is not set.  boards/${BOARD}/board.cmake must set EAS_BOARD_ARCH.")
endif()
set(ENV{ARCH} ${ARCH})

set(EAS_GENERATED_DIR ${CMAKE_BINARY_DIR}/include/generated)
set(EAS_AUTOCONF_H    ${EAS_GENERATED_DIR}/autoconf.h)
set(EAS_KCONFIG_CMAKE ${CMAKE_BINARY_DIR}/eas_kconfig.cmake)
set(EAS_DEFCONFIG     ${EAS_BOARD_DIR}/${BOARD}_defconfig)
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

set(EAS_KCONFIG_SCRIPT ${EAS_ROOT}/scripts/kconfig/run_kconfig.py)

# Track every Kconfig file so that edits re-trigger generation.
file(GLOB_RECURSE EAS_KCONFIG_FILES
    ${EAS_ROOT}/Kconfig
    ${EAS_ROOT}/*/Kconfig
    ${EAS_ROOT}/*/*/Kconfig
    ${EAS_ROOT}/*/*/*/Kconfig
)

add_custom_command(
    OUTPUT ${EAS_AUTOCONF_H} ${EAS_KCONFIG_CMAKE}
    # The command always reads EAS_DOTCONFIG (the build tree's .config)
    # as input -- not the seed DOTCONFIG (which may be the defconfig).
    # This way menuconfig/defconfig edits to .config are picked up.
    COMMAND ${Python3_EXECUTABLE} ${EAS_KCONFIG_SCRIPT}
            ${EAS_ROOT} ${BOARD} ${ARCH}
            ${EAS_ROOT}/Kconfig
            ${EAS_DOTCONFIG}
            ${EAS_DOTCONFIG}
            ${EAS_AUTOCONF_H}
            ${EAS_KCONFIG_CMAKE}
    DEPENDS ${EAS_KCONFIG_FILES} ${EAS_KCONFIG_SCRIPT} ${EAS_DOTCONFIG}
    COMMENT "Kconfig: generating autoconf.h"
)
add_custom_target(eas_kconfig DEPENDS ${EAS_AUTOCONF_H} ${EAS_KCONFIG_CMAKE})

if(NOT EXISTS ${EAS_AUTOCONF_H})
    # First configure run: generate now so the rest of the configure
    # step (include(), arch flags, linker script) sees the config.
    execute_process(
        COMMAND ${Python3_EXECUTABLE} ${EAS_KCONFIG_SCRIPT}
                ${EAS_ROOT} ${BOARD} ${ARCH}
                ${EAS_ROOT}/Kconfig
                ${DOTCONFIG}
                ${EAS_DOTCONFIG}
                ${EAS_AUTOCONF_H}
                ${EAS_KCONFIG_CMAKE}
        RESULT_VARIABLE _kconfig_rc
    )
    if(NOT _kconfig_rc EQUAL 0)
        message(FATAL_ERROR "kconfiglib run failed")
    endif()
endif()

include(${EAS_KCONFIG_CMAKE})

# Config-derived toolchain flags ----------------------------------------

set(EAS_ARCH_CFLAGS "")
if(CONFIG_ARCH_RISCV64_MARCH)
    list(APPEND EAS_ARCH_CFLAGS -march=${CONFIG_ARCH_RISCV64_MARCH})
endif()
if(CONFIG_ARCH_RISCV64_MABI)
    list(APPEND EAS_ARCH_CFLAGS -mabi=${CONFIG_ARCH_RISCV64_MABI})
endif()
