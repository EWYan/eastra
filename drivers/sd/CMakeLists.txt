#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#

if(CONFIG_SDIO_STM32)
    eas_library(eas_sdio_stm32
        SOURCES
            sdio_stm32.c
        CONFIG SDIO_STM32
    )
endif()

if(CONFIG_SD_SPI)
    eas_library(eas_sd_spi
        SOURCES
            sd_spi.c
        CONFIG SD_SPI
    )
endif()
