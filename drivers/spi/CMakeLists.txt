#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#

if(CONFIG_BCM2711_SPI)
    eas_library(eas_bcm2711_spi
        SOURCES
            bcm2711_spi.c
    )
endif()
