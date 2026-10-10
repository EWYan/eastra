#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#
# RPMsg static-vrings link over the IPC mailbox driver.
#

eas_library(eas_ipc_rpmsg
    SOURCES
        ipc.c
    CONFIG IPC_RPMSG
    DEPENDS eas_kernel eas_mailbox_nrfx
)
