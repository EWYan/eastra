#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#

# Dual mode by construction (the apps/ble_demo shape): this
# directory is a standalone build entry
#   cmake -S samples/commands/fs -B build/fs -DBOARD=<board> -GNinja
# (EAS_BASE defaults to the platform checkout this sample lives
# in; -D / environment overrides win), or a module selected with
# -DMODULES=samples/commands/fs (the group -DMODULES=samples/commands works too).
# (entry mode needs -DMANIFEST: the FatFs
# third-party checkout lives outside the platform tree)
cmake_minimum_required(VERSION 3.24)

if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    get_filename_component(EAS_BASE_HINT "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)
    find_package(Eas REQUIRED HINTS ${EAS_BASE} ${EAS_BASE_HINT} $ENV{EAS_BASE})

    project(fs C ASM)
endif()

# WHOLE_ARCHIVE: the shell command is registered through a linker
# section and references no symbols itself, so the object would
# be dropped from the archive without it.
eas_library(eas_sample_fs
    SOURCES
        fs.c
    CONFIG SAMPLE_FS
    WHOLE_ARCHIVE
)

# The sample is a FatFs consumer: same include path and forced
# ffconf.h as the fs library itself -- ff.h's object layouts follow
# the configuration, so the options must match translation unit for
# translation unit.
if(CONFIG_FS_FATFS)
    target_include_directories(eas_sample_fs PRIVATE
        ${EAS_EXT_FATFS}/source
    )
    target_compile_options(eas_sample_fs PRIVATE
        "SHELL:-include ${EAS_ROOT}/subsys/fs/fatfs/ffconf.h"
    )
endif()
