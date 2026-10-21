#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#

eas_library(eas_console
    SOURCES
        console.c
        stream.c
    CONFIG CONSOLE
    DEPENDS eas_serial
    # WHOLE_ARCHIVE: console.c carries the EARLY-level EAS_SYS_INIT
    # entry (the boards no longer call console_init by hand, so
    # nothing anchors the object).
    WHOLE_ARCHIVE
)
