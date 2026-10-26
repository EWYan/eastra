#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#

# Application-layer protocol clients: socket-level consumers of the
# public include/eas/net headers only -- no reach into the packet
# path or the stack's internal headers.  One library per protocol,
# each with its own Kconfig gate, mirroring the net_socket shape.

eas_library(net_sntp
    SOURCES
        sntp.c
    CONFIG SNTP
    DEPENDS net_socket
)

eas_library(net_dhcp
    SOURCES
        dhcp.c
    CONFIG DHCP
    DEPENDS net_socket
)

eas_library(net_dns
    SOURCES
        dns.c
    CONFIG DNS
    DEPENDS net_socket
)

eas_library(net_http
    SOURCES
        http.c
    CONFIG HTTP
    DEPENDS net_socket net_dns
    # WHOLE_ARCHIVE: the httpget shell command registers via a
    # linker section with nothing referencing the object.
    WHOLE_ARCHIVE
)
