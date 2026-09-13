#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#

# WHOLE_ARCHIVE: the blink shell command is registered through a
# linker section and references no symbols itself, so the object
# would be dropped from the archive without it.
eas_library(eas_sample_blink
    SOURCES
        blink.c
    CONFIG SAMPLE_BLINK
    WHOLE_ARCHIVE
)
