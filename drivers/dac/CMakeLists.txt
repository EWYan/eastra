#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#

if(CONFIG_DAC_STM32)
    eas_library(eas_dac_stm32
        SOURCES
            dac_stm32.c
        CONFIG DAC_STM32
    )
endif()
