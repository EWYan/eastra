#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#

if(CONFIG_ADC_STM32)
    eas_library(eas_adc_stm32
        SOURCES
            adc_stm32.c
        CONFIG ADC_STM32
    )
endif()
