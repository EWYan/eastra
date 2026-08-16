/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief Target-side net stack tests (part of test_kernel)
 *
 * Runs on the real target (QEMU virt + e1000, user-mode networking).
 * Two layers:
 *
 *   - Loopback-free unit checks of the stack plumbing that need no
 *     hardware: nbuf push/pull/put semantics, net_if add/route/
 *     broadcast, byte-order helpers.
 *
 *   - An on-wire UDP echo round-trip against the QEMU user-network
 *     gateway (10.0.2.2), skipped with a message when no NIC was
 *     registered (CONFIG_E1000 off, or device probe failed).
 *
 * The echo test requires a UDP echo server on the host: QEMU's user
 * networking forwards guest->host traffic, and 10.0.2.2 is the host
 * alias seen from the guest.  Start one with:
 *
 *   python3 -c "import socket;s=socket.socket(2,2);s.bind(('',7777));\
 *   d,a=s.recvfrom(2048);s.sendto(d,a)" & cmake --build ... --target qemu
 */

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <eas/sys/printk.h>
#include <eas/thread.h>

#include <eas/net/err.h>
#include <eas/net/ipv4.h>
#include <eas/net/net.h>
#include <eas/net/net_dev.h>
#include <eas/net/net_if.h>
#include <eas/net/nbuf.h>
#include <eas/net/udp.h>

#include "test_kernel.h"

EAS_TEST_DEFINE_COUNTER();

/* ---- nbuf --------------------------------------------------------------- */

static void test_nbuf_put_push_pull(void)
{
    struct nbuf *nb = nbuf_alloc(NET_NBUF_HEADROOM, 128);
    TEST_ASSERT_NOT_NULL(nb, "nbuf_alloc failed");

    /* put: publish received bytes. */
    uint8_t *rx = nbuf_put(nb, 10);
    TEST_ASSERT_NOT_NULL(rx, "nbuf_put(10) failed");
    TEST_ASSERT_EQ(nb->len, 10, "len after put");
    memset(rx, 0xAB, 10);

    /* put beyond capacity must fail. */
    TEST_ASSERT_NULL(nbuf_put(nb, nb->size + 1), "put beyond size accepted");

    /* pull: strip. */
    void *old = nbuf_pull(nb, 4);
    TEST_ASSERT_NOT_NULL(old, "nbuf_pull(4) failed");
    TEST_ASSERT_EQ(nb->len, 6, "len after pull");
    TEST_ASSERT_EQ(((uint8_t *)old)[0], 0xAB, "stripped data wrong");

    /* push: prepend. */
    uint8_t *hdr = nbuf_push(nb, 4);
    TEST_ASSERT_NOT_NULL(hdr, "nbuf_push(4) failed");
    TEST_ASSERT_EQ(nb->len, 10, "len after push");
    memset(hdr, 0xCD, 4);
    TEST_ASSERT_EQ(nb->payload[0], 0xCD, "pushed byte wrong");
    TEST_ASSERT_EQ(nb->payload[4], 0xAB, "payload shifted wrong");

    /* push beyond headroom must fail. */
    TEST_ASSERT_NULL(nbuf_push(nb, nb->size + 1), "push beyond size accepted");

    nbuf_free(nb);
    printk("  nbuf put/push/pull OK\n");
}

static void test_nbuf_refcount(void)
{
    struct nbuf *nb = nbuf_alloc(0, 16);
    TEST_ASSERT_NOT_NULL(nb, "nbuf_alloc failed");
    TEST_ASSERT_EQ(nb->ref, 1, "initial refcount");

    nb->ref++;
    nbuf_free(nb);
    TEST_ASSERT_EQ(nb->ref, 1, "refcount after one free");
    nbuf_free(nb);
    printk("  nbuf refcount OK\n");
}

/* ---- byte order --------------------------------------------------------- */

static void test_byteorder(void)
{
    TEST_ASSERT_EQ(net_htons(0x1234), 0x3412, "net_htons");
    TEST_ASSERT_EQ(net_ntohs(0x3412), 0x1234, "net_ntohs");
    TEST_ASSERT_EQ(net_htonl(0x12345678), 0x78563412, "net_htonl");
    TEST_ASSERT_EQ(net_ntohl(0x78563412), 0x12345678, "net_ntohl");

    uint32_t ip = NET_MAKE_IP(10, 0, 2, 15);
    TEST_ASSERT_EQ(NET_IP4_OCTET0(ip), 10, "octet0");
    TEST_ASSERT_EQ(NET_IP4_OCTET1(ip), 0, "octet1");
    TEST_ASSERT_EQ(NET_IP4_OCTET2(ip), 2, "octet2");
    TEST_ASSERT_EQ(NET_IP4_OCTET3(ip), 15, "octet3");
    printk("  byte-order helpers OK\n");
}

/* ---- net_if routing ----------------------------------------------------- */

static struct device fake_dev;
static struct net_if fake_if;

static void test_net_if_route(void)
{
    /* Fake device: plain zeroed struct device with no ops (only
     * routing/broadcast logic is exercised here; the stack-side
     * net_dev is embedded in the net_if). */
    memset(&fake_dev, 0, sizeof(fake_dev));

    /* First registered interface becomes the default automatically. */
    TEST_ASSERT_NULL(net_if_get_by_dev(&fake_dev), "no iface bound yet");
    net_if_add(&fake_if, &fake_dev, NET_MAKE_IP(192, 168, 50, 1), NET_MAKE_IP(255, 255, 255, 0),
               0);
    TEST_ASSERT_NOT_NULL(net_if_get_by_dev(&fake_dev), "bound iface not found");
    TEST_ASSERT_EQ(net_if_get_by_dev(&fake_dev), (long)&fake_if, "wrong iface found");

    net_if_set_up(&fake_if);

    /* On-subnet destination routes to our only interface. */
    struct net_if *r = ipv4_route(NET_MAKE_IP(192, 168, 50, 77), NULL);
    TEST_ASSERT_NOT_NULL(r, "no route to on-subnet dst");
    TEST_ASSERT_EQ(r, (long)&fake_if, "on-subnet dst routed elsewhere");

    /* Off-subnet destination falls back to the default interface. */
    r = ipv4_route(NET_MAKE_IP(8, 8, 8, 8), NULL);
    TEST_ASSERT_NOT_NULL(r, "no default route");

    /* Directed broadcast for our subnet. */
    TEST_ASSERT_TRUE(ipv4_is_broadcast(&fake_if, NET_MAKE_IP(192, 168, 50, 255)),
                     "subnet broadcast not recognized");
    TEST_ASSERT_TRUE(ipv4_is_broadcast(&fake_if, 0xFFFFFFFFu), "255.255.255.255 not recognized");
    TEST_ASSERT_FALSE(ipv4_is_broadcast(&fake_if, NET_MAKE_IP(192, 168, 50, 1)),
                      "own address misdetected as broadcast");

    /* Down interfaces must not be used for routing.  With both the
     * real (default) interface and our fake up, the fake is down so
     * off-subnet traffic must NOT route to it. */
    net_if_set_down(&fake_if);
    r = ipv4_route(NET_MAKE_IP(192, 168, 50, 77), NULL);
    TEST_ASSERT_NE(r, (long)&fake_if, "routed via down iface");
    net_if_set_up(&fake_if);

    /* Teardown: remove the fake entries so the echo test below (and
     * any later suites) see only the real e1000 interface. */
    net_if_remove(&fake_if);
    printk("  net_if route/broadcast OK\n");
}

/* ---- UDP echo round-trip over the e1000 --------------------------------- */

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
    /* Needs a registered, up interface -- i.e. the e1000 came up. */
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

    /* QEMU user networking: 10.0.2.2 is the host. */
    struct nbuf *tx = nbuf_alloc(NET_NBUF_HEADROOM, sizeof(payload) - 1);
    TEST_ASSERT_NOT_NULL(tx, "tx nbuf_alloc failed");
    memcpy(nbuf_put(tx, sizeof(payload) - 1), payload, sizeof(payload) - 1);

    net_err_t err = udp_sendto(sock, tx, NET_MAKE_IP(10, 0, 2, 2), ECHO_PORT);
    TEST_ASSERT_EQ(err, NET_ERR_OK, "udp_sendto failed");

    /* The net thread processes the reply asynchronously. */
    for (uint32_t waited = 0; waited < ECHO_WAIT_MS && !g_echo_got; waited += 50)
        eas_thread_sleep(50);

    if (!g_echo_got) {
        /* Host echo server absent -- count as failure so CI notices,
         * the run command starts one automatically. */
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

/* ---- suite entry --------------------------------------------------------- */

int test_net_run(void)
{
    EAS_TEST_RESET();

    printk("\n[test_net] running net stack tests...\n");

    test_nbuf_put_push_pull();
    test_nbuf_refcount();
    test_byteorder();
    test_net_if_route();
    test_udp_echo();

    return EAS_TEST_FAILURES();
}
