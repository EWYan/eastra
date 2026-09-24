#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#

# WHOLE_ARCHIVE: the sd shell command is registered through a
# linker section and references no symbols itself, so the object
# would be dropped from the archive without it.
eas_library(eas_sample_sd
    SOURCES
        sd.c
    CONFIG SAMPLE_SD
    DEPENDS eas_shell eas_sd_spi eas_sdio_stm32
    WHOLE_ARCHIVE
)
