#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#

eas_library(eas_ethernet
    SOURCES
        ethernet.c
        e1000.c
    CONFIG E1000
    DEPENDS net
)
