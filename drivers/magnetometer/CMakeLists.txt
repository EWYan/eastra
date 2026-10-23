#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#

if(CONFIG_ST480MC)
    eas_library(eas_st480mc
        SOURCES
            st480mc.c
        CONFIG ST480MC
        DEPENDS eas_i2c_stm32_soft
    )
endif()
