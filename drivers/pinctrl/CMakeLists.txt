#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#

# The STM32 pinctrl backend: applies DT pin groups through the gpio
# driver API (see the layering note in <eas/drivers/pinctrl.h>).  The
# DT template beside it renders pin groups only for boards that
# declare them; another family gets its own backend, not edits here.
if(CONFIG_GPIO_STM32)
    eas_library(eas_pinctrl_stm32
        SOURCES
            pinctrl_stm32.c
    )
endif()
