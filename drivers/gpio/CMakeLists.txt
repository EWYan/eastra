#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#

if(CONFIG_BCM2711_GPIO)
    eas_library(eas_bcm2711_gpio
        SOURCES
            bcm2711_gpio.c
    )
endif()
