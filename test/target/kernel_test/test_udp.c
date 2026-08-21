/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief "test_udp" shell command -- on-wire UDP echo round-trip
 *
 * Sends a datagram to the QEMU user-network gateway (10.0.2.2:7777)
 * and checks the echo reply.  Requires CONFIG_E1000 and a UDP echo
 * server on the host:
 *
 *   python3 scripts/test_udp_helper.py &
 *   cmake --build build/qemu_riscv64 --target qemu
 *   $ test_udp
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
#include <eas/net/nbuf.h>
#include <eas/net/udp.h>

#include "test_kernel.h"

EAS_TEST_DEFINE_COUNTER();

#define ECHO_PORT    7777u
#define ECHO_WAIT_MS 4000u

static struct nbuf *g_echo_nb;
static uint32_t g_echo_src_ip;
static uint16_t g_echo_src_port;
static volatile bool g_echo_got;

static void echo_recv(void *arg, struct udp_sock *sock, struct nbuf *nb, uint32_t src_ip,
                      uint16_t src_port)
{
    (void)arg;
    (void)sock;
    g_echo_nb       = nb;
    g_echo_src_ip   = src_ip;
    g_echo_src_port = src_port;
    g_echo_got      = true;
}

static void test_udp_echo(void)
{
    struct net_if *iface = net_if_default;
    if (iface == NULL) {
        printk("  udp echo: SKIPPED (no network device)\n");
        return;
    }

    static const uint8_t payload[] = "eastra udp echo test";

    struct udp_sock *sock = udp_new();
    TEST_ASSERT_NOT_NULL(sock, "udp_new failed");
    TEST_ASSERT_EQ(udp_bind(sock, 0, ECHO_PORT), NET_ERR_OK, "udp_bind failed");
    udp_recv(sock, echo_recv, NULL);

    struct nbuf *tx = nbuf_alloc(NET_NBUF_HEADROOM, sizeof(payload) - 1);
    TEST_ASSERT_NOT_NULL(tx, "tx nbuf_alloc failed");
    memcpy(nbuf_put(tx, sizeof(payload) - 1), payload, sizeof(payload) - 1);

    net_err_t err = udp_sendto(sock, tx, NET_MAKE_IP(10, 0, 2, 2), ECHO_PORT);
    TEST_ASSERT_EQ(err, NET_ERR_OK, "udp_sendto failed");

    for (uint32_t waited = 0; waited < ECHO_WAIT_MS && !g_echo_got; waited += 50)
        eas_thread_sleep(50);

    if (!g_echo_got) {
        TEST_CHECK(false, "no echo reply within timeout (host echo server running?)");
        udp_remove(sock);
        return;
    }

    TEST_ASSERT_TRUE(g_echo_nb->len == sizeof(payload) - 1 &&
                         memcmp(g_echo_nb->payload, payload, g_echo_nb->len) == 0,
                     "echo payload mismatch");
    nbuf_free(g_echo_nb);
    g_echo_nb = NULL;
    printk("  udp echo round-trip OK (host 10.0.2.2:%u)\n", ECHO_PORT);

    udp_remove(sock);
}

static void test_udp_cmd(struct eas_shell_cmd *self, uint32_t argc, char *argv[])
{
    (void)self;
    (void)argc;
    (void)argv;

    EAS_TEST_RESET();

    printk("\n[test_udp] running on-wire UDP echo test...\n");

    test_udp_echo();

    if (EAS_TEST_FAILURES() == 0)
        printk("\n[test_udp] ALL PASSED\n");
    else
        printk("\n[test_udp] %d FAILURE(S)\n", EAS_TEST_FAILURES());
}

EAS_SHELL_CMD_ADD(test_udp, test_udp_cmd, "run on-wire UDP echo test");
