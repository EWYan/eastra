#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#

eas_library(net
    SOURCES
        err.c
        nbuf.c
        checksum.c
        net_if.c
        ethernet.c
        arp.c
        ipv4.c
        udp.c
        tcp.c
        net.c
        memp.c
    CONFIG NET
    DEPENDS eas_kernel
)
