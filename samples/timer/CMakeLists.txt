#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#

# WHOLE_ARCHIVE: the timer shell command is registered through a
# linker section and references no symbols itself, so the object
# would be dropped from the archive without it.
eas_library(eas_sample_timer
    SOURCES
        timer.c
    CONFIG SAMPLE_TIMER
    DEPENDS eas_shell eas_timer_stm32
    WHOLE_ARCHIVE
)
