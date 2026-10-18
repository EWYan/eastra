#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#

# Dual mode by construction (the apps/ble_demo shape): this
# directory is a standalone build entry
#   cmake -S samples/commands/ping -B build/ping -DBOARD=<board> -GNinja
# (EAS_BASE defaults to the platform checkout this sample lives
# in; -D / environment overrides win), or a module selected with
# -DMODULES=samples/commands/ping (the group -DMODULES=samples/commands works too).
cmake_minimum_required(VERSION 3.24)

if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    get_filename_component(EAS_BASE_HINT "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)
    find_package(Eas REQUIRED HINTS ${EAS_BASE} ${EAS_BASE_HINT} $ENV{EAS_BASE})

    project(ping C ASM)
endif()

# WHOLE_ARCHIVE: the ping shell command is registered through a
# linker section and references no symbols itself, so the object
# would be dropped from the archive without it.
eas_library(eas_sample_ping
    SOURCES
        ping.c
    CONFIG SAMPLE_PING
    DEPENDS eas_shell
    WHOLE_ARCHIVE
)
