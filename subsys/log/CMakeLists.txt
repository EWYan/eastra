#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#

eas_library(eas_log
    SOURCES
        log.c
    CONFIG LOG
    DEPENDS eas_kernel
    # WHOLE_ARCHIVE: log.c carries the SYSTEM-level EAS_SYS_INIT
    # entry (the shell no longer anchors the object through its
    # eas_log_init call) and the "log" shell command, both
    # registered through linker sections / unreferenced symbols.
    WHOLE_ARCHIVE
)
