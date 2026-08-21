/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief "test_tcp" shell command -- on-wire TCP handshake tests
 *
 * Two end-to-end TCP handshakes against host-side peers (requires
 * CONFIG_E1000 and helper scripts running on the host):
 *
 *   1. eastra as client: tcp_connect() to a host TCP server on
 *      10.0.2.2:8888.
 *   2. eastra as server: tcp_listen() on port 9999; a host TCP
 *      client connects to localhost:9999 (QEMU hostfwd forwards to
 *      the guest).
 *
 * Both only check that the socket reaches ESTABLISHED; no data or
 * teardown.
 *
 * Run separately from test_kernel so the host-side helpers can be
 * started first and timing is not affected by the other test suites:
 *
 *   python3 scripts/test_helpers.py &  cmake --build ... --target qemu
 *   $ test_tcp
 */

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <eas/shell.h>
#include <eas/sys/printk.h>
#include <eas/thread.h>

#include <eas/net/err.h>
#include <eas/net/net.h>
#include <eas/net/net_if.h>
#include <eas/net/tcp.h>

#include "test_kernel.h"

EAS_TEST_DEFINE_COUNTER();

#define TCP_SRV_PORT  8888u
#define TCP_SRV_WAIT  5000u
#define TCP_CLI_PORT  9999u
#define TCP_CLI_WAIT  5000u

static void test_tcp_client_handshake(void)
{
    struct net_if *iface = net_if_default;
    if (iface == NULL) {
        printk("  tcp client handshake: SKIPPED (no network device)\n");
        return;
    }

    struct tcp_sock *sock = tcp_new();
    TEST_ASSERT_NOT_NULL(sock, "tcp_new failed");
    TEST_ASSERT_EQ(tcp_bind(sock, 0, 4242), NET_ERR_OK, "tcp_bind failed");

    net_lock();
    net_err_t err = tcp_connect(sock, NET_MAKE_IP(10, 0, 2, 2), TCP_SRV_PORT);
    net_unlock();
    TEST_ASSERT_EQ(err, NET_ERR_OK, "tcp_connect failed");

    for (uint32_t w = 0; w < TCP_SRV_WAIT && sock->state != TCP_ESTABLISHED; w += 50)
        eas_thread_sleep(50);

    TEST_ASSERT_EQ(sock->state, (long)TCP_ESTABLISHED,
                  "client handshake did not complete (host server on 10.0.2.2:8888?)");

    tcp_remove(sock);
    if (sock->state == TCP_ESTABLISHED)
        printk("  tcp client handshake OK (host 10.0.2.2:%u)\n", TCP_SRV_PORT);
}

static void test_tcp_server_handshake(void)
{
    struct net_if *iface = net_if_default;
    if (iface == NULL) {
        printk("  tcp server handshake: SKIPPED (no network device)\n");
        return;
    }

    struct tcp_sock *sock = tcp_new();
    TEST_ASSERT_NOT_NULL(sock, "tcp_new failed");
    TEST_ASSERT_EQ(tcp_listen(sock, 0, TCP_CLI_PORT), NET_ERR_OK, "tcp_listen failed");

    for (uint32_t w = 0; w < TCP_CLI_WAIT && sock->state != TCP_ESTABLISHED; w += 50)
        eas_thread_sleep(50);

    TEST_ASSERT_EQ(sock->state, (long)TCP_ESTABLISHED,
                  "server handshake did not complete (host client on :9999?)");

    tcp_remove(sock);
    if (sock->state == TCP_ESTABLISHED)
        printk("  tcp server handshake OK (guest :%u)\n", TCP_CLI_PORT);
}

static void test_tcp_cmd(struct eas_shell_cmd *self, uint32_t argc, char *argv[])
{
    (void)self;
    (void)argc;
    (void)argv;

    EAS_TEST_RESET();

    printk("\n[test_tcp] running on-wire TCP handshake tests...\n");

    test_tcp_client_handshake();
    test_tcp_server_handshake();

    if (EAS_TEST_FAILURES() == 0)
        printk("\n[test_tcp] ALL PASSED\n");
    else
        printk("\n[test_tcp] %d FAILURE(S)\n", EAS_TEST_FAILURES());
}

EAS_SHELL_CMD_ADD(test_tcp, test_tcp_cmd, "run on-wire TCP handshake tests");
