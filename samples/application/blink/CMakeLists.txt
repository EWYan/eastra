#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#

# Application samples are build ENTRIES only: they override the
# board's weak main(), so at most one may be linked into an image
# and it owns the build -- configure from this directory:
#
#   cmake -S samples/application/blink -B build/blink -DBOARD=<board>
#
# Extra modules (e.g. the command demos) ride along from this
# entry with -DMODULES=samples/commands.  Being pulled in as a
# MODULES entry or by a group expansion is a usage error, not a
# second build mode.
cmake_minimum_required(VERSION 3.24)

if(NOT CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    message(FATAL_ERROR
        "samples/application/blink is a build entry only (it defines main): "
        "configure it with cmake -S samples/application/blink, and select "
        "command demos with -DMODULES=samples/commands/... instead")
endif()

get_filename_component(EAS_BASE_HINT "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)
find_package(Eas REQUIRED HINTS ${EAS_BASE} ${EAS_BASE_HINT} $ENV{EAS_BASE})

project(blink C ASM)

# WHOLE_ARCHIVE: the blink shell command and the weak-main override
# register through linker sections / unreferenced symbols, so the
# object would be dropped from the archive without it.
eas_library(eas_sample_blink
    SOURCES
        blink.c
    CONFIG SAMPLE_BLINK
    WHOLE_ARCHIVE
)
