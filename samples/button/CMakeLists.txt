#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#

# WHOLE_ARCHIVE: the button shell command is registered through a
# linker section and references no symbols itself, so the object
# would be dropped from the archive without it.
eas_library(eas_sample_button
    SOURCES
        button.c
    CONFIG SAMPLE_BUTTON
    DEPENDS eas_shell
    WHOLE_ARCHIVE
)
