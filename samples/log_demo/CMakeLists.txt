#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#

# WHOLE_ARCHIVE: the logdemo shell command registers through a
# linker section and references no symbols itself.
eas_library(eas_sample_log_demo
    SOURCES
        main.c
    CONFIG SAMPLE_LOG_DEMO
    DEPENDS eas_log
    WHOLE_ARCHIVE
)
