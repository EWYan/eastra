#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#

if(CONFIG_FS_FATFS AND NOT EAS_WEST_TOPDIR)
    message(FATAL_ERROR
        "CONFIG_FS_FATFS needs the west workspace (third_party/fatfs). "
        "Bootstrap it with: python -m west init -l . && python -m west update")
endif()

set(EAS_FATFS_SRC ${EAS_WEST_TOPDIR}/third_party/fatfs/source)

eas_library(eas_fs_fatfs
    SOURCES
        fatfs_disk.c
        ${EAS_FATFS_SRC}/ff.c
        ${EAS_FATFS_SRC}/ffunicode.c
    CONFIG FS_FATFS
    DEPENDS eas_sd_card
)

# Force our ffconf.h into every TU (ours and the third-party ones):
# ff.h skips its own ffconf.h include once FFCONF_DEF is defined, so
# the upstream checkout stays pristine while the options below rule.
# Guarded: on the first configure pass the previous eas_kconfig.cmake
# (included before the Kconfig regenerates) has no CONFIG_FS_FATFS
# yet, and eas_library() emitted the INTERFACE stand-in.
if(CONFIG_FS_FATFS)
    target_compile_options(eas_fs_fatfs PRIVATE
        "SHELL:-include ${CMAKE_CURRENT_SOURCE_DIR}/ffconf.h"
    )

    # ff.h / diskio.h live in the upstream source directory.
    target_include_directories(eas_fs_fatfs PRIVATE
        ${EAS_FATFS_SRC}
    )
endif()
