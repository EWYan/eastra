#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#

eas_library(eas_console
    SOURCES
        console.c
        stream.c
    CONFIG CONSOLE
    DEPENDS eas_serial
)
