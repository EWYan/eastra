#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#

if(CONFIG_FSMC_SRAM_STM32)
    eas_library(eas_fsmc_sram_stm32
        SOURCES
            fsmc_sram_stm32.c
    )
endif()
