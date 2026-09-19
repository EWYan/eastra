#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#

# WHOLE_ARCHIVE: the dma shell command is registered through a
# linker section and references no symbols itself, so the object
# would be dropped from the archive without it.
eas_library(eas_sample_dma
    SOURCES
        dma.c
    CONFIG SAMPLE_DMA
    DEPENDS eas_shell eas_dma_stm32
    WHOLE_ARCHIVE
)
