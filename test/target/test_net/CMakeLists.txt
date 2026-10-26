#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#
# Target-side TCP/IP stack tests.
#
# Standalone shell commands, one library:
#
#   test_net    -- unit tests (nbuf, routing, byte order)
#   test_udp    -- on-wire UDP echo round-trip
#   test_tcp    -- TCP handshake/data unit tests + on-wire runs
#   test_socket -- BSD socket layer unit tests (needs NET_SOCKET)
#   socktest    -- socket API on-wire runs vs. the host helper
#                  (socktcp/sockudp/sockpoll; needs NET_SOCKET)
#   netstress   -- on-wire UDP stress (tx / rx / echo, vs. the PC helper)
#   test_dhcp   -- DHCP acquire over sockets (needs DHCP + NET_SOCKET)
#
# (The ICMP ping command lives in samples/commands/ping.)
#
# WHOLE_ARCHIVE: the shell commands are registered via a linker
# section with no symbol reference pointing at these objects, so
# --gc-sections would otherwise drop them.

set(EAS_TEST_NET_SOURCES
    test_net.c
    test_udp.c
    test_tcp.c
    netstress.c
)
if(CONFIG_NET_SOCKET)
    list(APPEND EAS_TEST_NET_SOURCES
        test_socket.c
        socktest.c
    )
endif()
if(CONFIG_DHCP)
    list(APPEND EAS_TEST_NET_SOURCES test_dhcp.c)
endif()

eas_library(eas_test_net
    SOURCES
        ${EAS_TEST_NET_SOURCES}
    CONFIG TEST
    DEPENDS eas_shell
    WHOLE_ARCHIVE
)
target_include_directories(eas_test_net PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${EAS_ROOT}/test/target
    ${EAS_ROOT}/subsys/net
)
