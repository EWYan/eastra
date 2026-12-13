#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#

if(CONFIG_FS_FATFS AND NOT EAS_EXT_FATFS)
    message(FATAL_ERROR
        "CONFIG_FS_FATFS needs the external FatFs sources.  Configure "
        "with -DEAS_EXTERNAL_ROOT=<dir> whose manifest.yaml provides "
        "EAS_EXT_FATFS to the FatFs checkout (see cmake/external.cmake).")
endif()

set(EAS_FATFS_SRC ${EAS_EXT_FATFS}/source)

eas_library(eas_fs_fatfs
    SOURCES
        fatfs_disk.c
        fatfs_vfs.c
        ${EAS_FATFS_SRC}/ff.c
        ${EAS_FATFS_SRC}/ffunicode.c
    CONFIG FS_FATFS
    DEPENDS eas_fs eas_sd_card
    WHOLE_ARCHIVE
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
