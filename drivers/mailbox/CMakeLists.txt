#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#

if(CONFIG_MAILBOX_NRFX)
    eas_library(eas_mailbox_nrfx
        SOURCES
            mailbox_nrf5340.c
    )
endif()
