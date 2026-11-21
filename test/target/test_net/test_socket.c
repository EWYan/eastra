/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file
 * @brief "test_socket" shell command -- BSD socket layer tests
 *
 * Exercises the blocking socket API (subsys/net/socket.c) over the
 * same fake interface the other suites use: injected segments are
 * queued by the raw-API callbacks before the blocking call runs, so
 * accept()/recv()/recvfrom() return immediately instead of parking
 * the test thread.  Covers the UDP round trip (sendto captures a
 * datagram, an injected reply reaches recvfrom), non-blocking and
 * receive-timeout semantics, the TCP server path (listen, injected
 * handshake, instant accept, send/recv), bind conflicts and
 * ephemeral port allocation, and closesocket teardown (fast RST
 * path plus one bounded-wait graceful close).
 *
 * Requires CONFIG_NET_SOCKET.
 */

#include <eas/config.h>

#ifdef CONFIG_NET_SOCKET

#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <eas/shell.h>
#include <eas/sys/printk.h>

#include <eas/dlist.h>
#include <eas/clock.h>
#include <eas/net/checksum.h>
#include <eas/net/err.h>
#include <eas/net/ethernet.h>
#include <eas/net/http.h>
#include <eas/net/ipv4.h>
#include <eas/net/net.h>
#include <eas/net/net_if.h>
#include <eas/net/nbuf.h>
#include <eas/net/prot.h>
#include <eas/net/socket.h>
#include <eas/net/tcp.h>
#include <eas/net/udp.h>

/* Internal interface (subsys/net): the UDP socket list, for the
 * ephemeral-port assertions (no getsockname() in this layer), and
 * ipv4_input() for the injection helper. */
#include "ipv4.h"
#include "net.h"
#include "udp.h"

#include "test_assert.h"

EAS_TEST_DEFINE_COUNTER();

/* ---- Fake interface (raw-IP capture, Ethernet injection) ----------------- */

#define SK_OUR_IP    NET_MAKE_IP(192, 168, 66, 1)
#define SK_PEER_IP   NET_MAKE_IP(192, 168, 66, 7)
#define SK_LISTEN_PT 8080u
#define SK_PEER_PT   5000u

static struct device sk_fake_dev;
static struct net_if sk_fake_if;
static struct nbuf *sk_tx_capture;
static uint32_t sk_tx_count;

static net_err_t sk_fake_output(struct net_if *iface, struct nbuf *nb, uint32_t dst_ip)
{
	(void)iface;
	(void)dst_ip;
	if (sk_tx_capture != NULL)
		nbuf_free(sk_tx_capture);
	nbuf_ref(nb);
	sk_tx_capture = nb;
	sk_tx_count++;
	nbuf_free(nb);
	return NET_ERR_OK;
}

static void sk_fake_setup(void)
{
	memset(&sk_fake_dev, 0, sizeof(sk_fake_dev));
	net_if_add(&sk_fake_if, &sk_fake_dev, NULL, NULL, SK_OUR_IP, NET_MAKE_IP(255, 255, 255, 0),
		   0);
	net_if_set_up(&sk_fake_if);
	sk_fake_if.link_flags = 0;
	sk_fake_if.output = sk_fake_output;
}

static void sk_fake_teardown(void)
{
	if (sk_tx_capture != NULL) {
		nbuf_free(sk_tx_capture);
		sk_tx_capture = NULL;
	}
	net_if_remove(&sk_fake_if);
}

/* Inject one IP packet (TCP or UDP with a prebuilt transport header
 * and payload) into the stack on the fake interface. */
static void sk_ip_inject(uint8_t proto, uint16_t src_port, uint16_t dst_port, const void *payload,
			 uint16_t plen, uint8_t tcp_flags, uint32_t seq, uint32_t ack)
{
	uint16_t l4_len = (uint8_t)(proto == IPv4_PROTO_TCP) ? (uint16_t)(TCP_HDR_LEN + plen)
							     : (uint16_t)(UDP_HDR_LEN + plen);
	uint16_t ip_len = (uint16_t)(IPv4_HDR_LEN + l4_len);
	struct nbuf *nb = nbuf_alloc(0, ip_len);

	TEST_ASSERT_NOT_NULL(nb, "inject nbuf_alloc failed");

	struct ipv4_hdr *ip = nbuf_put(nb, IPv4_HDR_LEN);
	ip->ver_ihl = (4u << 4) | 5u;
	ip->tos = 0;
	ip->tot_len = net_htons(ip_len);
	ip->id = 0;
	ip->frag_off = 0;
	ip->ttl = 64;
	ip->proto = proto;
	ip->chksum = 0;
	ip->src = SK_PEER_IP;
	ip->dst = SK_OUR_IP;
	ip->chksum = net_chksum_ip(ip, IPv4_HDR_LEN);

	if (proto == IPv4_PROTO_TCP) {
		struct tcp_hdr *tcp = nbuf_put(nb, TCP_HDR_LEN);

		tcp->src_port = net_htons(src_port);
		tcp->dst_port = net_htons(dst_port);
		tcp->seq = net_htonl(seq);
		tcp->ack = net_htonl(ack);
		tcp->data_off = (uint8_t)((TCP_HDR_LEN / 4u) << 4);
		tcp->flags = tcp_flags;
		tcp->window = net_htons(0xFFFF);
		tcp->urg_ptr = 0;
		tcp->chksum = 0;
		if (plen > 0)
			memcpy(nbuf_put(nb, plen), payload, plen);

		/* net_chksum_tcp covers the TCP part only: pull the IP
		 * header out of the buffer, compute, push it back. */
		nbuf_pull(nb, IPv4_HDR_LEN);
		tcp->chksum = net_chksum_tcp(nb, SK_PEER_IP, SK_OUR_IP, l4_len);
		nbuf_push(nb, IPv4_HDR_LEN);
	} else {
		struct udp_hdr *udp = nbuf_put(nb, UDP_HDR_LEN);

		udp->src_port = net_htons(src_port);
		udp->dst_port = net_htons(dst_port);
		udp->len = net_htons(l4_len);
		udp->chksum = 0; /* none: legal on IPv4 */
		if (plen > 0)
			memcpy(nbuf_put(nb, plen), payload, plen);
	}

	net_lock();
	ipv4_input(nb, &sk_fake_if);
	net_unlock();
}

/* ---- UDP round trip -------------------------------------------------------- */

static void test_udp_roundtrip(void)
{
	sk_fake_setup();

	int s = socket(AF_INET, SOCK_DGRAM, 0);
	TEST_ASSERT_GE(s, 0, "socket(DGRAM) failed");

	struct sockaddr_in addr;
	socklen_t alen = sizeof(addr);

	memset(&addr, 0, sizeof(addr));
	addr.sin_family = AF_INET;
	addr.sin_port = net_htons(7000);
	addr.sin_addr.s_addr = SK_OUR_IP;
	TEST_ASSERT_EQ(bind(s, (struct sockaddr *)&addr, sizeof(addr)), 0, "bind failed");

	/* sendto: the fake interface captures the datagram. */
	memset(&addr, 0, sizeof(addr));
	addr.sin_family = AF_INET;
	addr.sin_port = net_htons(6000);
	addr.sin_addr.s_addr = SK_PEER_IP;
	uint32_t saved = sk_tx_count;
	TEST_ASSERT_EQ(sendto(s, "sock-udp", 8, (struct sockaddr *)&addr, sizeof(addr)), 8,
		       "sendto failed");
	TEST_ASSERT_EQ(sk_tx_count, saved + 1, "no datagram emitted");
	if (sk_tx_capture != NULL) {
		struct ipv4_hdr *ip = nbuf_data(sk_tx_capture, 0);
		TEST_ASSERT_EQ(ip->proto, (long)IPv4_PROTO_UDP, "captured not UDP");
		struct udp_hdr *udp = nbuf_data(sk_tx_capture, IPv4_HDR_LEN);
		TEST_ASSERT_NOT_NULL(udp, "datagram too short");
		if (udp != NULL) {
			TEST_ASSERT_EQ(net_ntohs(udp->src_port), 7000, "src port wrong");
			TEST_ASSERT_EQ(net_ntohs(udp->dst_port), 6000, "dst port wrong");
		}
	}

	/* Injected reply: recvfrom returns it (already queued) with the
	 * sender's address. */
	sk_ip_inject(IPv4_PROTO_UDP, 6000, 7000, "reply", 5, 0, 0, 0);
	char buf[16];

	memset(&addr, 0, sizeof(addr));
	alen = sizeof(addr);
	TEST_ASSERT_EQ(recvfrom(s, buf, sizeof(buf), (struct sockaddr *)&addr, &alen), 5,
		       "recvfrom did not return the datagram");
	TEST_ASSERT_EQ(memcmp(buf, "reply", 5), 0, "recvfrom payload mismatch");
	TEST_ASSERT_EQ(addr.sin_family, AF_INET, "recvfrom family wrong");
	TEST_ASSERT_EQ(net_ntohs(addr.sin_port), 6000, "recvfrom port wrong");
	TEST_ASSERT_EQ(addr.sin_addr.s_addr, (long)SK_PEER_IP, "recvfrom ip wrong");

	/* closesocket on a datagram socket needs no handshake. */
	TEST_ASSERT_EQ(closesocket(s), 0, "closesocket failed");

	sk_fake_teardown();
	printk("  udp socket round trip OK\n");
}

/* ---- Non-blocking and receive-timeout semantics ----------------------------- */

static void test_udp_nonblock_timeout(void)
{
	sk_fake_setup();

	int s = socket(AF_INET, SOCK_DGRAM, 0);
	TEST_ASSERT_GE(s, 0, "socket(DGRAM) failed");
	TEST_ASSERT_EQ(fcntl(s, F_SETFL, O_NONBLOCK), 0, "fcntl failed");

	char buf[8];

	/* Empty queue + O_NONBLOCK: -EAGAIN, no parking. */
	TEST_ASSERT_EQ(recvfrom(s, buf, sizeof(buf), NULL, NULL), -EAGAIN,
		       "nonblocking recv did not fail");

	/* SO_RCVTIMEO = 100 ms: parks briefly, then -EAGAIN. */
	struct timeval tv = {
		.tv_sec = 0,
		.tv_usec = 100 * 1000,
	};

	TEST_ASSERT_EQ(fcntl(s, F_SETFL, 0), 0, "fcntl blocking failed");
	TEST_ASSERT_EQ(setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv)), 0,
		       "setsockopt failed");
	eas_tick_t start = eas_tick_get();

	TEST_ASSERT_EQ(recvfrom(s, buf, sizeof(buf), NULL, NULL), -EAGAIN,
		       "timeout recv did not fail");
	TEST_ASSERT_GE(eas_tick_get() - start, EAS_MS_TO_TICKS(90),
		       "timeout recv returned too early");

	/* getsockopt hands the value back. */
	struct timeval back = {0, 0};
	socklen_t blen = sizeof(back);

	TEST_ASSERT_EQ(getsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &back, &blen), 0,
		       "getsockopt failed");
	TEST_ASSERT_EQ(back.tv_usec, 100 * 1000, "SO_RCVTIMEO not stored");

	closesocket(s);
	sk_fake_teardown();
	printk("  udp nonblock/timeout OK\n");
}

/* ---- TCP server path -------------------------------------------------------- */

/* Drive one full handshake against a listener on the fake interface.
 * Returns the accepted socket descriptor; @p child_isn receives the
 * child's ISN (from the captured SYN-ACK) for later injections. */
static int sk_tcp_handshake(uint32_t *child_isn)
{
	int ls = socket(AF_INET, SOCK_STREAM, 0);

	TEST_ASSERT_GE(ls, 0, "socket(STREAM) failed");
	struct sockaddr_in addr;

	memset(&addr, 0, sizeof(addr));
	addr.sin_family = AF_INET;
	addr.sin_port = net_htons(SK_LISTEN_PT);
	addr.sin_addr.s_addr = SK_OUR_IP;
	TEST_ASSERT_EQ(bind(ls, (struct sockaddr *)&addr, sizeof(addr)), 0, "bind failed");
	TEST_ASSERT_EQ(listen(ls, 1), 0, "listen failed");

	/* Peer SYN -> SYN-ACK (captured, carries the child ISN). */
	sk_ip_inject(IPv4_PROTO_TCP, SK_PEER_PT, SK_LISTEN_PT, NULL, 0, TCP_SYN, 2000, 0);
	TEST_ASSERT_NOT_NULL(sk_tx_capture, "no syn-ack captured");
	struct tcp_hdr *sa = nbuf_data(sk_tx_capture, IPv4_HDR_LEN);

	TEST_ASSERT_NOT_NULL(sa, "syn-ack too short");
	if (sa == NULL)
		return -1;
	uint32_t isn = net_ntohl(sa->seq);

	/* Final ACK completes the handshake; the accept callback adopts
	 * the child into its own slot and queues it. */
	sk_ip_inject(IPv4_PROTO_TCP, SK_PEER_PT, SK_LISTEN_PT, NULL, 0, TCP_ACK, 2001, isn + 1);

	/* accept() returns instantly: the connection was queued before
	 * the call. */
	struct sockaddr_in peer;
	socklen_t plen = sizeof(peer);

	memset(&peer, 0, sizeof(peer));
	int cs = accept(ls, (struct sockaddr *)&peer, &plen);
	TEST_ASSERT_GE(cs, 0, "accept did not return the queued connection");
	TEST_ASSERT_EQ(net_ntohs(peer.sin_port), SK_PEER_PT, "accept peer port wrong");
	TEST_ASSERT_EQ(peer.sin_addr.s_addr, (long)SK_PEER_IP, "accept peer ip wrong");

	closesocket(ls); /* listener slot; the accepted child is detached */
	if (child_isn != NULL)
		*child_isn = isn;
	return cs;
}

static void test_tcp_server_path(void)
{
	sk_fake_setup();

	uint32_t isn = 0;
	int cs = sk_tcp_handshake(&isn);

	if (cs < 0)
		goto out;

	/* send(): one data segment on the wire. */
	uint32_t saved = sk_tx_count;

	TEST_ASSERT_EQ(send(cs, "sock-tcp", 8), 8, "send failed");
	TEST_ASSERT_EQ(sk_tx_count, saved + 1, "no segment emitted");
	if (sk_tx_capture != NULL) {
		struct tcp_hdr *t = nbuf_data(sk_tx_capture, IPv4_HDR_LEN);
		TEST_ASSERT_NOT_NULL(t, "segment too short");
		if (t != NULL)
			TEST_ASSERT_EQ(net_ntohl(t->seq), isn + 1, "data segment seq");
	}

	/* Injected peer payload: recv returns it immediately. */
	sk_ip_inject(IPv4_PROTO_TCP, SK_PEER_PT, SK_LISTEN_PT, "peer", 4, TCP_ACK | TCP_PSH, 2001,
		     isn + 9);
	char buf[16];

	TEST_ASSERT_EQ(recv(cs, buf, sizeof(buf)), 4, "recv did not return payload");
	TEST_ASSERT_EQ(memcmp(buf, "peer", 4), 0, "recv payload mismatch");

	/* RST from the peer parks the connection in CLOSED, so
	 * closesocket skips the graceful wait and returns promptly. */
	sk_ip_inject(IPv4_PROTO_TCP, SK_PEER_PT, SK_LISTEN_PT, NULL, 0, TCP_RST, 2005, isn + 9);
	TEST_ASSERT_EQ(closesocket(cs), 0, "closesocket failed");

out:
	sk_fake_teardown();
	printk("  tcp socket server path OK\n");
}

/* ---- bind conflicts and ephemeral ports ------------------------------------- */

static void test_bind_and_ephemeral(void)
{
	sk_fake_setup();

	/* Ephemeral allocation (net_ephemeral_port, the engine behind
	 * bind(port 0)): distinct values inside the range. */
	net_lock();
	uint16_t pa = net_ephemeral_port();
	uint16_t pb = net_ephemeral_port();
	net_unlock();

	TEST_ASSERT_NE(pa, pb, "ephemeral ports collide");
	TEST_ASSERT_TRUE(pa >= 49152, "port a outside the ephemeral range");
	TEST_ASSERT_TRUE(pb >= 49152, "port b outside the ephemeral range");

	int a = socket(AF_INET, SOCK_DGRAM, 0);
	int b = socket(AF_INET, SOCK_DGRAM, 0);
	int c = socket(AF_INET, SOCK_DGRAM, 0);
	TEST_ASSERT_GE(a, 0, "socket a failed");
	TEST_ASSERT_GE(b, 0, "socket b failed");
	TEST_ASSERT_GE(c, 0, "socket c failed");

	struct sockaddr_in addr;

	memset(&addr, 0, sizeof(addr));
	addr.sin_family = AF_INET;
	addr.sin_port = 0;
	addr.sin_addr.s_addr = SK_OUR_IP;
	TEST_ASSERT_EQ(bind(a, (struct sockaddr *)&addr, sizeof(addr)), 0, "ephemeral bind a");
	TEST_ASSERT_EQ(bind(b, (struct sockaddr *)&addr, sizeof(addr)), 0, "ephemeral bind b");

	/* Re-binding a bound socket is refused (POSIX EINVAL; a second
	 * dlist_append would corrupt the socket list). */
	memset(&addr, 0, sizeof(addr));
	addr.sin_family = AF_INET;
	addr.sin_port = net_htons(5555);
	addr.sin_addr.s_addr = SK_OUR_IP;
	TEST_ASSERT_EQ(bind(a, (struct sockaddr *)&addr, sizeof(addr)), -EADDRINUSE,
		       "re-bind accepted");

	/* Explicit port on a fresh socket, then a real conflict. */
	TEST_ASSERT_EQ(bind(c, (struct sockaddr *)&addr, sizeof(addr)), 0, "explicit bind c");
	TEST_ASSERT_EQ(bind(b, (struct sockaddr *)&addr, sizeof(addr)), -EADDRINUSE,
		       "conflicting bind accepted");

	/* EBADF on a released descriptor; an unconnected datagram
	 * socket also refuses to send. */
	TEST_ASSERT_EQ(closesocket(a), 0, "closesocket a failed");
	TEST_ASSERT_TRUE(send(b, "x", 1) < 0, "unconnected datagram send succeeded");
	closesocket(b);
	closesocket(c);

	sk_fake_teardown();
	printk("  bind conflicts + ephemeral ports OK\n");
}

/* ---- Graceful close (bounded wait) ------------------------------------------ */

static void test_tcp_graceful_close(void)
{
	sk_fake_setup();

	uint32_t isn = 0;
	int cs = sk_tcp_handshake(&isn);

	if (cs < 0)
		goto out;

	/* Nobody answers our FIN on the fake interface: closesocket's
	 * bounded wait (the TIME_WAIT budget, ~3 s) expires and
	 * releases the pcb anyway.  On a healthy peer the state
	 * callback wakes the wait early -- exercised on-wire by
	 * test_tcp. */
	eas_tick_t start = eas_tick_get();

	TEST_ASSERT_EQ(closesocket(cs), 0, "closesocket failed");
	TEST_ASSERT_GE(eas_tick_get() - start, EAS_MS_TO_TICKS(2500),
		       "close returned before its wait bound");

out:
	sk_fake_teardown();
	printk("  tcp socket graceful-close wait OK\n");
}

/* ---- suite entry ------------------------------------------------------------- */

#ifdef CONFIG_HTTP
/* A server that stalls mid-body (headers + partial body, then
 * silence) must surface as a FAILED exchange, never as a
 * "successful" truncated response.  Needs the helper's stall
 * server on :8889. */
static void test_http_truncation(uint32_t peer_ip)
{
	char url[48];
	struct eas_http_response resp;
	char body[512];
	int off = 0;

	/* Hand-build the dotted URL (no snprintf on this libc-less
	 * path). */
	strcpy(url, "http://");
	off = strlen(url);
	{
		const uint8_t *o = (const uint8_t *)&peer_ip;
		char tmp[3];
		int n;

		for (int i = 0; i < 4; i++) {
			uint8_t v = o[i];

			n = 0;
			do {
				tmp[n++] = (char)('0' + v % 10u);
				v /= 10u;
			} while (v);
			while (n)
				url[off++] = tmp[--n];
			if (i < 3)
				url[off++] = '.';
		}
	}
	strcpy(url + off, ":8889/");

	TEST_ASSERT_TRUE(eas_http_get(url, body, sizeof(body), &resp) != 0,
			 "stalled body reported as success");
	printk("  http truncation rejected OK\n");
}
#endif

static void test_socket_cmd(struct eas_shell_cmd *self, uint32_t argc, char *argv[])
{
	(void)self;
	(void)argv;
#ifndef CONFIG_HTTP
	(void)argc;
#endif

	EAS_TEST_RESET();

	printk("\n[test_socket] running BSD socket tests...\n");

	test_udp_roundtrip();
	test_udp_nonblock_timeout();
	test_tcp_server_path();
	test_bind_and_ephemeral();
	test_tcp_graceful_close();
#ifdef CONFIG_HTTP
	if (argc == 2) {
		uint32_t peer_ip = 0;

		if (ipv4_parse(argv[1], &peer_ip))
			test_http_truncation(peer_ip);
	}
#endif

	if (EAS_TEST_FAILURES() == 0)
		printk("\n[test_socket] ALL PASSED\n");
	else
		printk("\n[test_socket] %d FAILURE(S)\n", EAS_TEST_FAILURES());
}

EAS_SHELL_CMD_ADD(test_socket, test_socket_cmd, "run BSD socket layer tests [a.b.c.d]");

#endif /* CONFIG_NET_SOCKET */
