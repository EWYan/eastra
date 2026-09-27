#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#

# WHOLE_ARCHIVE: the shell commands are registered through a linker
# section and reference no symbols themselves, so the object would
# be dropped from the archive without it.
eas_library(eas_sample_socktest
    SOURCES
        socktest.c
    CONFIG SOCKTEST
    WHOLE_ARCHIVE
)
