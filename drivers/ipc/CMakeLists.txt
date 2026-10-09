#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#

if(CONFIG_IPC_NRFX)
    eas_library(eas_ipc_nrfx
        SOURCES
            ipc_nrf5340.c
    )
endif()
