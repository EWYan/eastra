#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#

if(CONFIG_BCM2711_I2C)
    eas_library(eas_bcm2711_i2c
        SOURCES
            bcm2711_i2c.c
    )
endif()
