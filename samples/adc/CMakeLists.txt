#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#

# WHOLE_ARCHIVE: the adc shell command is registered through a
# linker section and references no symbols itself, so the object
# would be dropped from the archive without it.
eas_library(eas_sample_adc
    SOURCES
        adc.c
    CONFIG SAMPLE_ADC
    DEPENDS eas_shell eas_adc_stm32
    WHOLE_ARCHIVE
)
