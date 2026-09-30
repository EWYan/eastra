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
        icmp.c
        udp.c
        tcp.c
        tcp_recv.c
        tcp_send.c
        tcp_window.c
        tcp_timer.c
        net.c
        memp.c
        config.c
    CONFIG NET
    DEPENDS eas_kernel
)

eas_library(net_socket
    SOURCES
        socket.c
    CONFIG NET_SOCKET
    DEPENDS net eas_kernel
)
