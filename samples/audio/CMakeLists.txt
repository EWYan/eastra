#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#

# WHOLE_ARCHIVE: the audio shell command is registered through a
# linker section and references no symbols itself, so the object
# would be dropped from the archive without it.
eas_library(eas_sample_audio
    SOURCES
        audio.c
    CONFIG SAMPLE_AUDIO
    DEPENDS eas_shell
    WHOLE_ARCHIVE
)
