#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#
# VFS layer (subsys/fs) plus one subdirectory per filesystem port;
# each gates itself on its own CONFIG_* symbol.
#

eas_library(eas_fs
    SOURCES
        vfs.c
    CONFIG FS
    DEPENDS eas_kernel
)

eas_library(eas_fs_poll
    SOURCES
        poll.c
    CONFIG FS_POLL
    DEPENDS eas_kernel
)

add_subdirectory(fatfs)
