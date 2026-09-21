#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#

if(CONFIG_TIMER_STM32)
    eas_library(eas_timer_stm32
        SOURCES
            timer_stm32.c
        CONFIG TIMER_STM32
    )
endif()
