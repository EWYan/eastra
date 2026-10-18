#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#

# Application samples are build ENTRIES only -- this file is the
# reference shape for developing your own application (the
# external-root product variant is apps/ble_demo): the application
# owns the build and overrides the board's weak main().
#
#   cmake -S samples/application/log_demo -B build/log_demo -DBOARD=<board>
#
# Extra modules (e.g. the command demos) ride along from this
# entry with -DMODULES=samples/commands.  Being pulled in as a
# MODULES entry or by a group expansion is a usage error, not a
# second build mode.
cmake_minimum_required(VERSION 3.24)

if(NOT CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    message(FATAL_ERROR
        "samples/application/log_demo is a build entry only (it defines "
        "main): configure it with cmake -S samples/application/log_demo, "
        "and select command demos with -DMODULES=samples/commands/... instead")
endif()

get_filename_component(EAS_BASE_HINT "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)
find_package(Eas REQUIRED HINTS ${EAS_BASE} ${EAS_BASE_HINT} $ENV{EAS_BASE})

project(log_demo C ASM)

# WHOLE_ARCHIVE: the logdemo shell command and the weak-main
# override register through linker sections / unreferenced symbols,
# so the object would be dropped from the archive without it.
eas_library(eas_sample_log_demo
    SOURCES
        main.c
    CONFIG SAMPLE_LOG_DEMO
    DEPENDS eas_log
    WHOLE_ARCHIVE
)
