#
# Copyright (c) 2026 eastra contributors
#

eas_library(eas_console
    SOURCES
        console.c
        stream.c
    CONFIGS
        EAS_CONSOLE
        EAS_CONSOLE
    DEPENDS
        eas_serial
)
