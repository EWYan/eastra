#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#

if(CONFIG_BCM2711_I2C)
    eas_library(eas_bcm2711_i2c
        SOURCES
            bcm2711_i2c.c
    )
endif()

if(CONFIG_I2C_STM32)
    eas_library(eas_i2c_stm32
        SOURCES
            i2c_stm32.c
    )
endif()

if(CONFIG_I2C_STM32_SOFT)
    eas_library(eas_i2c_stm32_soft
        SOURCES
            i2c_soft_stm32.c
    )
endif()
