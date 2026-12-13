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
    # WHOLE_ARCHIVE: net.c and config.c carry the SYSTEM-level
    # EAS_SYS_INIT entries of the net chain (net_init prio 30,
    # net_config_entry prio 60); nothing references those objects
    # otherwise (config.c's net_config_init lost its board-side
    # caller when the chain became entry-driven).
    WHOLE_ARCHIVE
)

eas_library(net_socket
    SOURCES
        socket.c
    CONFIG NET_SOCKET
    DEPENDS net eas_kernel eas_fs_poll
)

# Application-layer protocol clients (SNTP today, DNS/DHCP when
# they arrive), one Kconfig-gated library each.
add_subdirectory(lib)
