#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#

if(CONFIG_BCM2711_GPIO)
    eas_library(eas_bcm2711_gpio
        SOURCES
            bcm2711_gpio.c
    )
endif()

if(CONFIG_GPIO_STM32)
    eas_library(eas_gpio_stm32
        SOURCES
            gpio_stm32.c
    )
endif()

if(CONFIG_GPIO_NRFX)
    eas_library(eas_gpio_nrfx
        SOURCES
            gpio_nrfx.c
    )
endif()
