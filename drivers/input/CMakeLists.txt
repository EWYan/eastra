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
