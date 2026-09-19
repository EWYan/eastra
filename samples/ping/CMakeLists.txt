#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#

# WHOLE_ARCHIVE: the ping shell command is registered through a
# linker section and references no symbols itself, so the object
# would be dropped from the archive without it.
eas_library(eas_sample_ping
    SOURCES
        ping.c
    CONFIG SAMPLE_PING
    DEPENDS eas_shell
    WHOLE_ARCHIVE
)
