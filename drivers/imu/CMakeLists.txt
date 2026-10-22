#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#

if(CONFIG_QMA6100P)
    eas_library(eas_qma6100p
        SOURCES
            qma6100p.c
        CONFIG QMA6100P
        DEPENDS eas_i2c_stm32_soft
    )
endif()
