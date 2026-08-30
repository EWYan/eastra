/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief "test_net" shell command -- net stack unit tests
 *
 * Loopback-free unit checks of the stack plumbing that need no
 * hardware: nbuf push/pull/put semantics, net_if add/route/
 * broadcast, byte-order helpers.
 *
 * TCP tests (passive handshake unit test + on-wire client/server
 * handshake) live in test_tcp.c as a separate "test_tcp" shell
 * command.  The on-wire UDP echo test lives in test_udp.c.
 */

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <eas/shell.h>
#include <eas/sys/printk.h>

#include <eas/net/err.h>
#include <eas/net/ipv4.h>
#include <eas/net/net.h>
#include <eas/net/net_if.h>
#include <eas/net/nbuf.h>

#include "test_assert.h"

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
    net_if_add(&fake_if, &fake_dev, NULL, NULL, NET_MAKE_IP(192, 168, 50, 1),
               NET_MAKE_IP(255, 255, 255, 0), 0);
    TEST_ASSERT_NOT_NULL(net_if_get_by_dev(&fake_dev), "bound iface not found");
    TEST_ASSERT_EQ(net_if_get_by_dev(&fake_dev), (long)&fake_if, "wrong iface found");

    net_if_set_up(&fake_if);

    /* On-subnet destination routes to our only interface. */
    struct net_if *r = ipv4_route(NET_MAKE_IP(192, 168, 50, 77));
    TEST_ASSERT_NOT_NULL(r, "no route to on-subnet dst");
    TEST_ASSERT_EQ(r, (long)&fake_if, "on-subnet dst routed elsewhere");

    /* Off-subnet destination falls back to the default interface. */
    r = ipv4_route(NET_MAKE_IP(8, 8, 8, 8));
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
    r = ipv4_route(NET_MAKE_IP(192, 168, 50, 77));
    TEST_ASSERT_NE(r, (long)&fake_if, "routed via down iface");
    net_if_set_up(&fake_if);

    /* Teardown: remove the fake entries so the echo test below (and
     * any later suites) see only the real e1000 interface. */
    net_if_remove(&fake_if);
    printk("  net_if route/broadcast OK\n");
}

/* ---- suite entry --------------------------------------------------------- */

static void test_net_cmd(struct eas_shell_cmd *self, uint32_t argc, char *argv[])
{
    (void)self;
    (void)argc;
    (void)argv;

    EAS_TEST_RESET();

    printk("\n[test_net] running net stack unit tests...\n");

    test_nbuf_put_push_pull();
    test_nbuf_refcount();
    test_byteorder();
    test_net_if_route();

    if (EAS_TEST_FAILURES() == 0)
        printk("\n[test_net] ALL PASSED\n");
    else
        printk("\n[test_net] %d FAILURE(S)\n", EAS_TEST_FAILURES());
}

EAS_SHELL_CMD_ADD(test_net, test_net_cmd, "run net stack unit tests");
