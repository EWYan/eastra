#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#

# Application samples are build ENTRIES only -- this file is the
# reference shape for developing your own application (the
# external-root product variant is apps/ble_demo): the application
# owns the build and overrides the board's weak main().
#
#   cmake -S samples/application/bleprph -B build/bleprph -DBOARD=<board>
#   (needs -DMANIFEST: the mynewt-nimble third-party checkout lives
#    outside the platform tree)
#
# Extra modules (e.g. the command demos) ride along from this
# entry with -DMODULES=samples/commands.  Being pulled in as a
# MODULES entry or by a group expansion is a usage error, not a
# second build mode.
cmake_minimum_required(VERSION 3.24)

if(NOT CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    message(FATAL_ERROR
        "samples/application/bleprph is a build entry only (it defines "
        "main): configure it with cmake -S samples/application/bleprph, "
        "and select command demos with -DMODULES=samples/commands/... instead")
endif()

get_filename_component(EAS_BASE_HINT "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)
find_package(Eas REQUIRED HINTS ${EAS_BASE} ${EAS_BASE_HINT} $ENV{EAS_BASE})

project(bleprph C ASM)

# WHOLE_ARCHIVE: the bt shell command and the weak-main override
# register through linker sections / unreferenced symbols, so the
# object would be dropped from the archive without it.
eas_library(eas_sample_bt_bleprph
    SOURCES
        bleprph.c
    CONFIG SAMPLE_BT_BLEPRPH
    DEPENDS eas_bluetooth
    WHOLE_ARCHIVE
)

if(CONFIG_SAMPLE_BT_BLEPRPH)
    target_include_directories(eas_sample_bt_bleprph PRIVATE
        ${EAS_BT_NIMBLE_INCLUDE}
    )
endif()
