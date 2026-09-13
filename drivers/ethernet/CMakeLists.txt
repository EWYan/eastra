#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#

eas_library(eas_ethernet
    SOURCES
        e1000.c
    CONFIG E1000
    DEPENDS net
)

eas_library(eas_eth_stm32
    SOURCES
        eth_stm32.c
    CONFIG ETH_STM32
    DEPENDS net
)
