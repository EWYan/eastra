#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#

eas_library(eas_log
    SOURCES
        log.c
    CONFIG LOG
    DEPENDS eas_kernel
)
