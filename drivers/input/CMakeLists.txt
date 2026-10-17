#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#

if(CONFIG_GPIO_KEYS)
    eas_library(eas_gpio_keys
        SOURCES
            gpio_keys.c
        CONFIG GPIO_KEYS
        DEPENDS eas_input
    )
endif()

if(CONFIG_GT9XXX)
    eas_library(eas_gt9xxx
        SOURCES
            gt9xxx.c
        CONFIG GT9XXX
        DEPENDS eas_input
    )
endif()
