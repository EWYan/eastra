#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#

if(CONFIG_DMA_STM32)
    eas_library(eas_dma_stm32
        SOURCES
            dma_stm32.c
        CONFIG DMA_STM32
    )
endif()
