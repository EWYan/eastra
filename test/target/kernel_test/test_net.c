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
 *   - Two on-wire TCP handshake round-trips against host-side peers:
 *     eastra as client (connecting to 10.0.2.2:8888) and eastra
 *     as server (listening on :9999, reached via QEMU hostfwd).  Both
 *     require the helper python one-liners started on the host first:
 *
 *       python3 -c "import socket,time;s=socket.socket();s.setsockopt(1,2,1);\
 *       s.bind(('',8888));s.listen(1);a,_=s.accept();time.sleep(5);a.close()" &
 *       (sleep 3; python3 -c "import socket,sys;s=socket.socket();\
 *       s.connect(('127.0.0.1',9999));time.sleep(5);s.close()") &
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

#include <eas/net/checksum.h>
#include <eas/net/err.h>
#include <eas/net/ethernet.h>
#include <eas/net/ipv4.h>
#include <eas/net/net.h>
#include <eas/net/net_if.h>
#include <eas/net/nbuf.h>
#include <eas/net/prot.h>
#include <eas/net/tcp.h>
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

/* ---- TCP passive handshake (unit, no hardware) -------------------------- */

/* A fake interface used only to route TX'd segments into a captured
 * nbuf instead of the real driver.  Registered so ipv4_output() can
 * pick its src IP without going through arp_output(). */
static struct device tcp_fake_dev;
static struct net_if tcp_fake_if;
static struct nbuf *tcp_tx_capture;
static uint32_t tcp_tx_count;

static net_err_t tcp_capture_output(struct net_if *iface, struct nbuf *nb, uint32_t dst_ip)
{
    (void)iface;
    (void)dst_ip;
    /* Free the previous capture (test code inspects after each step). */
    if (tcp_tx_capture != NULL)
        nbuf_free(tcp_tx_capture);
    tcp_tx_capture = nb;
    tcp_tx_count++;
    return NET_ERR_OK;
}

/* Build an Ethernet+IP+TCP segment nbuf and feed it to the stack via
 * ethernet_input().  @p payload/plen may be 0/NULL for control segs.
 * The TCP checksum is computed over the pseudo-header. */
static void tcp_inject(struct net_if *iface, uint32_t src_ip, uint32_t dst_ip,
                        uint16_t src_port, uint16_t dst_port, uint8_t flags, uint32_t seq,
                        uint32_t ack, const void *payload, size_t plen)
{
    uint16_t tcp_len = (uint16_t)(TCP_HDR_LEN + plen);
    uint16_t ip_len  = (uint16_t)(IPv4_HDR_LEN + tcp_len);
    uint16_t frame_len = (uint16_t)(ETH_HDR_LEN + ip_len);

    struct nbuf *nb = nbuf_alloc(0, frame_len);
    TEST_ASSERT_NOT_NULL(nb, "inject nbuf_alloc failed");

    /* Ethernet header. */
    struct eth_hdr *eth = nbuf_put(nb, ETH_HDR_LEN);
    memset(eth->dst, 0x02, ETH_ADDR_LEN);   /* any non-broadcast */
    memset(eth->src, 0x03, ETH_ADDR_LEN);
    eth->type = net_htons(ETH_TYPE_IPv4);

    /* IPv4 header. */
    struct ipv4_hdr *ip = nbuf_put(nb, IPv4_HDR_LEN);
    ip->ver_ihl  = (4u << 4) | 5u;
    ip->tos      = 0;
    ip->tot_len  = net_htons(ip_len);
    ip->id       = 0;
    ip->frag_off = 0;
    ip->ttl      = 64;
    ip->proto    = IPv4_PROTO_TCP;
    ip->chksum   = 0;
    ip->src      = src_ip;
    ip->dst      = dst_ip;
    ip->chksum   = net_chksum_ip(ip, IPv4_HDR_LEN);

    /* TCP header. */
    struct tcp_hdr *tcp = nbuf_put(nb, TCP_HDR_LEN);
    tcp->src_port  = net_htons(src_port);
    tcp->dst_port  = net_htons(dst_port);
    tcp->seq       = net_htonl(seq);
    tcp->ack       = net_htonl(ack);
    tcp->data_off = (uint8_t)((TCP_HDR_LEN / 4u) << 4);
    tcp->flags     = flags;
    tcp->window    = net_htons(0xFFFF);
    tcp->urg_ptr   = 0;
    tcp->chksum    = 0;
    if (plen > 0)
        memcpy(nbuf_put(nb, (uint16_t)plen), payload, plen);

    /* TCP checksum covers the whole segment we just built. */
    /* Rewind to the TCP header for the checksum call. */
    void *p = nbuf_data(nb, ETH_HDR_LEN + IPv4_HDR_LEN);
    (void)p;
    /* net_chksum_tcp reads from nb->payload; we need payload pointing
     * at the TCP header.  Use a separate nbuf view by pulling ETH+IP. */
    nbuf_pull(nb, ETH_HDR_LEN + IPv4_HDR_LEN);
    tcp->chksum = net_chksum_tcp(nb, src_ip, dst_ip, tcp_len);
    /* Restore payload so ethernet_input sees the Ethernet header. */
    nbuf_push(nb, ETH_HDR_LEN + IPv4_HDR_LEN);

    net_lock();
    ethernet_input(nb, iface);
    net_unlock();
}

static void test_tcp_passive_handshake(void)
{
    memset(&tcp_fake_dev, 0, sizeof(tcp_fake_dev));
    net_if_add(&tcp_fake_if, &tcp_fake_dev, NET_MAKE_IP(192, 168, 99, 1),
               NET_MAKE_IP(255, 255, 255, 0), 0);
    net_if_set_up(&tcp_fake_if);
    /* Override the ARP output hook with our capture so TX'd segments
     * land in tcp_tx_capture instead of going to a real driver. */
    tcp_fake_if.link_flags = 0;
    tcp_fake_if.output = tcp_capture_output;

    struct tcp_sock *sock = tcp_new();
    TEST_ASSERT_NOT_NULL(sock, "tcp_new failed");
    TEST_ASSERT_EQ(tcp_listen(sock, NET_MAKE_IP(192, 168, 99, 1), 8080), NET_ERR_OK,
                  "tcp_listen failed");

    /* Peer is on the fake interface's subnet so ipv4_route() returns
     * tcp_fake_if (and thus our capture_output) for the SYN-ACK. */
    uint32_t peer_ip  = NET_MAKE_IP(192, 168, 99, 7);
    uint32_t our_ip   = NET_MAKE_IP(192, 168, 99, 1);
    uint16_t peer_port = 5000;

    /* Step 1: feed SYN.  Should flip the socket to SYN_RCVD and emit a
     * SYN-ACK. */
    uint32_t saved_count = tcp_tx_count;
    tcp_inject(&tcp_fake_if, peer_ip, our_ip, peer_port, 8080, TCP_SYN, 1000, 0, NULL, 0);

    TEST_ASSERT_EQ(sock->state, (long)TCP_SYN_RCVD, "state after SYN");
    TEST_ASSERT_EQ(tcp_tx_count, saved_count + 1, "SYN-ACK emitted");
    TEST_ASSERT_NOT_NULL(tcp_tx_capture, "no SYN-ACK captured");

    /* The captured TX nbuf was handed to ipv4_output() which pushed
     * the IP header on top of the TCP segment.  Strip it to inspect. */
    /* Capture path: ipv4_output -> iface->output (= tcp_capture_output).
     * The nbuf at that point has IP header at head; pull it. */
    struct nbuf *cap = tcp_tx_capture;
    TEST_ASSERT_GE(cap->len, (long)(IPv4_HDR_LEN + TCP_HDR_LEN), "captured too short");
    struct ipv4_hdr *ip_cap = nbuf_data(cap, 0);
    TEST_ASSERT_EQ(ip_cap->proto, (long)IPv4_PROTO_TCP, "captured proto");
    nbuf_pull(cap, IPv4_HDR_LEN);
    struct tcp_hdr *sa = nbuf_data(cap, 0);
    TEST_ASSERT_EQ(sa->flags, (long)(TCP_SYN | TCP_ACK), "SYN-ACK flags");
    TEST_ASSERT_EQ(net_ntohl(sa->ack), 1001u, "SYN-ACK ack number");
    uint32_t isn = net_ntohl(sa->seq);
    /* Restore cap->payload for the next free. */
    nbuf_push(cap, IPv4_HDR_LEN);

    /* Step 2: feed the matching ACK.  Should flip to ESTABLISHED. */
    saved_count = tcp_tx_count;
    tcp_inject(&tcp_fake_if, peer_ip, our_ip, peer_port, 8080, TCP_ACK, 1001, isn + 1, NULL, 0);

    TEST_ASSERT_EQ(sock->state, (long)TCP_ESTABLISHED, "state after ACK");
    TEST_ASSERT_EQ(tcp_tx_count, saved_count, "no TX expected on final ACK");

    if (tcp_tx_capture != NULL) {
        nbuf_free(tcp_tx_capture);
        tcp_tx_capture = NULL;
    }
    tcp_remove(sock);
    net_if_remove(&tcp_fake_if);
    printk("  tcp passive handshake OK\n");
}

/* ---- TCP end-to-end handshake over the e1000 ---------------------------- */

/* Two on-wire TCP handshakes against host-side peers (started by the
 * test script):
 *
 *   1. eastra as client: tcp_connect() to a host TCP server on
 *      10.0.2.2:8888.
 *   2. eastra as server: tcp_listen() on port 9999; a host TCP
 *      client connects to localhost:9999 (QEMU hostfwd forwards to
 *      the guest).
 *
 * Both only check that the socket reaches ESTABLISHED; no data or
 * teardown.  Requires CONFIG_E1000 and the helper python script
 * running on the host.
 */
#define TCP_SRV_PORT  8888u   /* host-side server port (client test)  */
#define TCP_SRV_WAIT  5000u   /* max ms for the client handshake     */
#define TCP_CLI_PORT  9999u   /* guest-side server port (server test)*/
#define TCP_CLI_WAIT  5000u   /* max ms for the server handshake     */

static void test_tcp_client_handshake(void)
{
    struct net_if *iface = net_if_default;
    if (iface == NULL) {
        printk("  tcp client handshake: SKIPPED (no network device)\n");
        return;
    }

    struct tcp_sock *sock = tcp_new();
    TEST_ASSERT_NOT_NULL(sock, "tcp_new failed");
    /* Bind to any local address so ipv4_output picks the route's
     * source IP; use an ephemeral port that the host won't collide
     * with. */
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
    test_tcp_passive_handshake();
    test_tcp_client_handshake();
    test_tcp_server_handshake();

    return EAS_TEST_FAILURES();
}
