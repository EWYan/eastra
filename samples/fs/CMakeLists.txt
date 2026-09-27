#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#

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
        ${EAS_WEST_TOPDIR}/third_party/fatfs/source
    )
    target_compile_options(eas_sample_fs PRIVATE
        "SHELL:-include ${EAS_ROOT}/subsys/fs/fatfs/ffconf.h"
    )
endif()
