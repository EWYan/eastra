#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#

if(CONFIG_DHT11)
    eas_library(eas_dht11
        SOURCES
            dht11.c
        CONFIG DHT11
    )
endif()
