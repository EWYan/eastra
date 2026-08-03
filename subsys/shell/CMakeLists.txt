#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#

eas_library(eas_shell
    SOURCES
        shell.c
    CONFIG SHELL
    DEPENDS eas_console
)
