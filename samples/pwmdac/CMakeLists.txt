#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#

# WHOLE_ARCHIVE: the pwmdac shell command is registered through a
# linker section and references no symbols itself, so the object
# would be dropped from the archive without it.
eas_library(eas_sample_pwmdac
    SOURCES
        pwmdac.c
    CONFIG SAMPLE_PWMDAC
    DEPENDS eas_shell eas_timer_stm32 eas_adc_stm32
    WHOLE_ARCHIVE
)
