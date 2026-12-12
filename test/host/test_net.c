/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 * SPDX-License-Identifier: Apache-2.0
 *
 * Host-side unit tests for subsys/net: nbuf, IPv4, ICMP, TCP, and BSD
 * sockets over an in-memory capture net_if.
 */

#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <eas/clock.h>
#include <eas/device.h>
#include <eas/mm.h>
#include <eas/net/checksum.h>
#include <eas/net/err.h>
#include <eas/net/ipv4.h>
#include <eas/net/nbuf.h>
#include <eas/net/net.h>
#include <eas/net/net_if.h>
#include <eas/net/prot.h>
#include <eas/net/socket.h>
#include <eas/net/tcp.h>
#include <eas/thread.h>

#include "init.h"
#include "ipv4.h"
#include "tcp.h"
#include "udp.h"
#include <clock.h>
#include <sched.h>

/* ---- Host kernel & capture net_if harness ------------------------------ */

static uint8_t host_heap_mem[256u * 1024u];
static struct eas_thread main_thread;
static char main_stack[4096];

static void dummy_entry(void *arg)
{
	(void)arg;
}

/* Captured outbound IPv4 packets from the stack. */
#define CAP_MAX 16
#define CAP_LEN 1600

struct cap_pkt {
	uint8_t data[CAP_LEN];
	uint16_t len;
	uint32_t nexthop;
};

static struct cap_pkt cap_ring[CAP_MAX];
static int cap_count;

static void cap_reset(void)
{
	cap_count = 0;
}

static net_err_t fake_ip_output(struct net_if *iface, struct nbuf *nb, uint32_t dst_ip)
{
	(void)iface;
	if (cap_count < CAP_MAX && nb->tot_len <= CAP_LEN) {
		nbuf_copyout(nb, 0, cap_ring[cap_count].data, nb->tot_len);
		cap_ring[cap_count].len = nb->tot_len;
		cap_ring[cap_count].nexthop = dst_ip;
		cap_count++;
	}
	nbuf_free(nb);
	return NET_ERR_OK;
}

static net_err_t fake_dev_output(const struct device *dev, const void *data, size_t len)
{
	(void)dev;
	if (cap_count < CAP_MAX && len <= CAP_LEN) {
		memcpy(cap_ring[cap_count].data, data, len);
		cap_ring[cap_count].len = (uint16_t)len;
		cap_ring[cap_count].nexthop = 0;
		cap_count++;
	}
	return NET_ERR_OK;
}

static const struct device fake_dev = {.name = "fake0"};
static struct net_if fake_iface;

static uint32_t ip4(uint8_t a, uint8_t b, uint8_t c, uint8_t d)
{
	return NET_MAKE_IP(a, b, c, d);
}

static void net_env_init(void)
{
	assert(eas_malloc_init(host_heap_mem, sizeof(host_heap_mem)) == 0);
	eas_kernel_init();
	assert(eas_thread_create(&main_thread, "host_main", 20, main_stack, sizeof(main_stack),
				 dummy_entry, NULL) != NULL);
	g_current_thread = &main_thread;

	assert(net_init() == 0);
	assert(net_if_add(&fake_iface, &fake_dev, NULL, fake_ip_output, ip4(192, 168, 10, 10),
			  ip4(255, 255, 255, 0), ip4(192, 168, 10, 1)) != NULL);
	fake_iface.mtu = 1500;
	fake_iface.dev_output = fake_dev_output;
	net_if_set_up(&fake_iface);
	net_if_set_default(&fake_iface);
}

/* Build and inject a TCP segment with an optional MSS option (kind=2, len=4). */
static void inject_tcp_mss(uint32_t src_ip, uint16_t src_port, uint32_t dst_ip, uint16_t dst_port,
			   uint8_t flags, uint32_t seq, uint32_t ack, uint16_t wnd,
			   uint16_t opt_mss, const void *payload, uint16_t plen)
{
	uint16_t opt_len = (opt_mss != 0) ? 4u : 0u;
	uint16_t hdr_len = (uint16_t)(TCP_HDR_LEN + opt_len);
	struct nbuf *nb = nbuf_alloc(NET_NBUF_HEADROOM, (uint16_t)(hdr_len + plen));
	assert(nb != NULL);
	struct tcp_hdr *th = nbuf_put(nb, (uint16_t)(hdr_len + plen));
	assert(th != NULL);

	th->src_port = net_htons(src_port);
	th->dst_port = net_htons(dst_port);
	th->seq = net_htonl(seq);
	th->ack = net_htonl(ack);
	th->data_off = (uint8_t)((hdr_len / 4u) << 4);
	th->flags = flags;
	th->window = net_htons(wnd);
	th->chksum = 0;
	th->urg_ptr = 0;
	if (opt_len != 0) {
		uint8_t *opts = (uint8_t *)th + TCP_HDR_LEN;
		opts[0] = 2u;
		opts[1] = 4u;
		opts[2] = (uint8_t)(opt_mss >> 8);
		opts[3] = (uint8_t)(opt_mss & 0xFFu);
	}
	if (plen > 0)
		memcpy((uint8_t *)th + hdr_len, payload, plen);
	th->chksum = net_chksum_tcp(nb, src_ip, dst_ip, nb->len);

	net_lock();
	tcp_input(nb, &fake_iface, src_ip, dst_ip);
	net_unlock();
}

static void inject_tcp(uint32_t src_ip, uint16_t src_port, uint32_t dst_ip, uint16_t dst_port,
		       uint8_t flags, uint32_t seq, uint32_t ack, uint16_t wnd, const void *payload,
		       uint16_t plen)
{
	inject_tcp_mss(src_ip, src_port, dst_ip, dst_port, flags, seq, ack, wnd, 0, payload, plen);
}

/* ---- P0 Tests ---------------------------------------------------------- */

/* Bug 1: nbuf_put() must account for headroom so payload+len+size never
 * exceeds head+size. */
static void test_nbuf_put_headroom_bounds(void)
{
	struct nbuf *nb = nbuf_alloc(64, 32);
	assert(nb != NULL);
	assert(nbuf_put(nb, 32) != NULL);
	/* Tailroom is now 0; any further put must fail even though
	 * nb->len (32) + 1 <= nb->size (96). */
	assert(nbuf_put(nb, 1) == NULL);
	assert(nb->len == 32);
	nbuf_free(nb);

	/* Single put larger than tailroom must also fail. */
	nb = nbuf_alloc(64, 32);
	assert(nb != NULL);
	assert(nbuf_put(nb, 33) == NULL);
	assert(nb->len == 0);
	nbuf_free(nb);

	puts("  nbuf_put headroom bounds OK");
}

/* Bug 2: seg_split_tail() must preserve valid TCP flags on the split tail
 * even when the memp slot previously held a segment with different flags
 * (e.g. TCP_FIN). */
static void test_tcp_split_tail_flags(void)
{
	/* Poison all recycled tcp_seg slots with stale TCP_FIN flag. */
	struct tcp_seg *poison[8];
	for (int i = 0; i < 8; i++) {
		poison[i] = tcp_seg_alloc();
		assert(poison[i] != NULL);
		poison[i]->flags = TCP_FIN;
	}
	for (int i = 0; i < 8; i++)
		tcp_seg_free(poison[i]);

	struct tcp_sock *s = tcp_new();
	assert(s != NULL);
	assert(tcp_bind(s, 0, 50001) == NET_ERR_OK);

	uint32_t peer = ip4(192, 168, 10, 1);
	cap_reset();
	assert(tcp_connect(s, peer, 8080) == NET_ERR_OK);
	assert(cap_count == 1);
	uint32_t our_isn = s->snd_una;

	/* Peer responds with SYN-ACK advertising a tiny window of 4 bytes. */
	cap_reset();
	inject_tcp(peer, 8080, fake_iface.ip_addr, 50001, TCP_SYN | TCP_ACK, 1000, our_isn + 1, 4,
		   NULL, 0);
	assert(s->state == TCP_ESTABLISHED);
	assert(s->snd_wnd == 4);

	/* Send 10 bytes: 4 go out immediately, 6 split into a tail segment. */
	cap_reset();
	assert(tcp_send(s, "0123456789", 10) == NET_ERR_OK);
	assert(cap_count == 1);
	struct tcp_hdr *th1 = (struct tcp_hdr *)(cap_ring[0].data + IPv4_HDR_LEN);
	assert((th1->flags & TCP_ACK) != 0);
	assert((th1->flags & TCP_FIN) == 0);

	/* Peer ACKs the 4 bytes and opens window to 100: tail 6 bytes go out. */
	cap_reset();
	inject_tcp(peer, 8080, fake_iface.ip_addr, 50001, TCP_ACK, 1001, our_isn + 5, 100, NULL, 0);
	assert(cap_count == 1);
	struct tcp_hdr *th2 = (struct tcp_hdr *)(cap_ring[0].data + IPv4_HDR_LEN);
	/* Tail segment must carry TCP_ACK | TCP_PSH and NEVER stale TCP_FIN. */
	assert((th2->flags & TCP_ACK) != 0);
	assert((th2->flags & TCP_FIN) == 0);
	assert(cap_ring[0].len == IPv4_HDR_LEN + TCP_HDR_LEN + 6);

	tcp_remove(s);
	puts("  tcp seg_split_tail flags OK");
}

/* Bug 3: tcp_send_persist_probe() must not read past a 0-byte queued FIN
 * segment and emit a 1-byte data payload at snd_nxt. */
static void test_tcp_persist_probe_queued_fin(void)
{
	struct tcp_sock *s = tcp_new();
	assert(s != NULL);
	assert(tcp_bind(s, 0, 50002) == NET_ERR_OK);

	uint32_t peer = ip4(192, 168, 10, 1);
	assert(tcp_connect(s, peer, 8081) == NET_ERR_OK);
	uint32_t our_isn = s->snd_una;

	/* Handshake with window = 4: send 8 bytes (4 in flight, 4 on unsent),
	 * call tcp_close() (queues FIN behind the 4 unsent bytes), then ACK
	 * the first 4 with window = 4 so the second 4 go out, leaving only the
	 * queued FIN at the head of unsent with the window full. */
	inject_tcp(peer, 8081, fake_iface.ip_addr, 50002, TCP_SYN | TCP_ACK, 2000, our_isn + 1, 4,
		   NULL, 0);
	assert(s->state == TCP_ESTABLISHED);
	assert(tcp_send(s, "12345678", 8) == NET_ERR_OK);
	assert(tcp_close(s) == NET_ERR_OK);
	inject_tcp(peer, 8081, fake_iface.ip_addr, 50002, TCP_ACK, 2001, our_isn + 5, 4, NULL, 0);
	assert(!dlist_is_empty(&s->unsent));

	cap_reset();
	net_lock();
	tcp_send_persist_probe(s);
	net_unlock();

	/* Must emit a 0-byte window-probe ACK at snd_nxt - 1 (never 1 byte
	 * of out-of-bounds garbage data at snd_nxt). */
	assert(cap_count == 1);
	assert(cap_ring[0].len == IPv4_HDR_LEN + TCP_HDR_LEN);
	struct tcp_hdr *th = (struct tcp_hdr *)(cap_ring[0].data + IPv4_HDR_LEN);
	assert(net_ntohl(th->seq) == s->snd_nxt - 1u);

	tcp_remove(s);
	puts("  tcp persist probe on queued FIN OK");
}

/* Bug 4: ICMP protocol-unreachable must respect orig_len (never over-read
 * past short payloads) and must not reply to broadcast packets. */
static void test_icmp_unreach_bounds_and_bcast(void)
{
	uint32_t peer = ip4(192, 168, 10, 1);

	/* 4a. Unicast short unknown-protocol datagram (only 2 bytes payload). */
	struct nbuf *nb = nbuf_alloc(NET_NBUF_HEADROOM, IPv4_HDR_LEN + 2);
	assert(nb != NULL);
	struct ipv4_hdr *ip = nbuf_put(nb, IPv4_HDR_LEN + 2);
	assert(ip != NULL);
	memset(ip, 0, IPv4_HDR_LEN + 2);
	ip->ver_ihl = (4u << 4) | 5u;
	ip->tot_len = net_htons(IPv4_HDR_LEN + 2);
	ip->ttl = 64;
	ip->proto = 250; /* unknown */
	ip->src = peer;
	ip->dst = fake_iface.ip_addr;
	ip->chksum = net_chksum_ip(ip, IPv4_HDR_LEN);
	((uint8_t *)ip)[IPv4_HDR_LEN] = 0xDE;
	((uint8_t *)ip)[IPv4_HDR_LEN + 1] = 0xAD;

	cap_reset();
	net_lock();
	ipv4_input(nb, &fake_iface);
	net_unlock();

	assert(cap_count == 1);
	/* Outer IP (20) + ICMP hdr (4) + unused (4) + quoted IP (20) + 2 payload = 50. */
	assert(cap_ring[0].len == IPv4_HDR_LEN + ICMP_HDR_LEN + 4u + IPv4_HDR_LEN + 2u);
	uint8_t *icmp = cap_ring[0].data + IPv4_HDR_LEN;
	assert(icmp[0] == ICMP_TYPE_DST_UNREACH);
	assert(icmp[1] == ICMP_CODE_PROTO_UNREACH);
	assert(net_chksum(icmp, cap_ring[0].len - IPv4_HDR_LEN) == 0);

	/* 4b. Broadcast unknown-protocol datagram must NOT trigger ICMP error. */
	nb = nbuf_alloc(NET_NBUF_HEADROOM, IPv4_HDR_LEN + 8);
	assert(nb != NULL);
	nb->flags |= NBUF_FLAG_BROADCAST;
	ip = nbuf_put(nb, IPv4_HDR_LEN + 8);
	assert(ip != NULL);
	memset(ip, 0, IPv4_HDR_LEN + 8);
	ip->ver_ihl = (4u << 4) | 5u;
	ip->tot_len = net_htons(IPv4_HDR_LEN + 8);
	ip->ttl = 64;
	ip->proto = 250;
	ip->src = peer;
	ip->dst = ip4(192, 168, 10, 255);
	ip->chksum = net_chksum_ip(ip, IPv4_HDR_LEN);

	cap_reset();
	net_lock();
	ipv4_input(nb, &fake_iface);
	net_unlock();
	assert(cap_count == 0);

	puts("  icmp_dest_unreach bounds + broadcast suppress OK");
}

/* Bug 5: SYN_SENT receiving an unacceptable ACK must send RST back to
 * the peer (dst == peer), not back to ourselves. */
static void test_tcp_syn_sent_bad_ack_rst_direction(void)
{
	struct tcp_sock *s = tcp_new();
	assert(s != NULL);
	assert(tcp_bind(s, 0, 50003) == NET_ERR_OK);

	uint32_t peer = ip4(192, 168, 10, 1);
	assert(tcp_connect(s, peer, 8082) == NET_ERR_OK);
	assert(s->state == TCP_SYN_SENT);

	cap_reset();
	inject_tcp(peer, 8082, fake_iface.ip_addr, 50003, TCP_ACK, 5000, s->snd_nxt + 99, 1024,
		   NULL, 0);

	assert(cap_count == 1);
	struct ipv4_hdr *ip = (struct ipv4_hdr *)cap_ring[0].data;
	struct tcp_hdr *th = (struct tcp_hdr *)(cap_ring[0].data + IPv4_HDR_LEN);
	assert(ip->src == fake_iface.ip_addr);
	assert(ip->dst == peer);
	assert(net_ntohs(th->src_port) == 50003);
	assert(net_ntohs(th->dst_port) == 8082);
	assert((th->flags & TCP_RST) != 0);
	assert(net_ntohl(th->seq) == s->snd_nxt + 99);

	tcp_remove(s);
	puts("  tcp SYN_SENT bad-ACK RST direction OK");
}

/* Bug 6 & 7: poll() must report POLLERR on a reset/closed TCP socket and
 * POLLIN on a listener with a pending connection; select() must clear
 * non-ready descriptors from readfds/writefds/exceptfds. */
static void test_socket_poll_and_select_bugs(void)
{
	/* 6a. select() clears non-ready FDs when another FD is ready. */
	int s_ready = socket(AF_INET, SOCK_DGRAM, 0);
	int s_idle = socket(AF_INET, SOCK_DGRAM, 0);
	assert(s_ready >= 0 && s_idle >= 0);

	struct sockaddr_in sa;
	memset(&sa, 0, sizeof(sa));
	sa.sin_family = AF_INET;
	sa.sin_port = net_htons(50010);
	assert(bind(s_ready, (const struct sockaddr *)&sa, sizeof(sa)) == 0);
	sa.sin_port = net_htons(50011);
	assert(bind(s_idle, (const struct sockaddr *)&sa, sizeof(sa)) == 0);

	/* Inject one UDP datagram to s_ready (port 50010). */
	struct nbuf *nb = nbuf_alloc(NET_NBUF_HEADROOM, UDP_HDR_LEN + 4);
	assert(nb != NULL);
	struct udp_hdr *uh = nbuf_put(nb, UDP_HDR_LEN + 4);
	uh->src_port = net_htons(40000);
	uh->dst_port = net_htons(50010);
	uh->len = net_htons(UDP_HDR_LEN + 4);
	uh->chksum = 0;
	memcpy((uint8_t *)uh + UDP_HDR_LEN, "ping", 4);
	net_lock();
	udp_input(nb, &fake_iface, ip4(192, 168, 10, 1), fake_iface.ip_addr);
	net_unlock();

	fd_set rfds;
	FD_ZERO(&rfds);
	FD_SET(s_ready, &rfds);
	FD_SET(s_idle, &rfds);
	struct timeval tv = {.tv_sec = 0, .tv_usec = 0};
	int rc = select((s_idle > s_ready ? s_idle : s_ready) + 1, &rfds, NULL, NULL, &tv);
	assert(rc == 1);
	assert(FD_ISSET(s_ready, &rfds) != 0);
	assert(FD_ISSET(s_idle, &rfds) == 0); /* must be cleared! */

	closesocket(s_ready);
	closesocket(s_idle);

	/* 7a. poll() reports POLLIN | POLLERR on a peer-reset TCP socket. */
	int s_cli = socket(AF_INET, SOCK_STREAM, 0);
	assert(s_cli >= 0);
	assert(eas_fcntl(s_cli, F_SETFL, O_NONBLOCK) == 0);
	sa.sin_port = net_htons(50012);
	assert(bind(s_cli, (const struct sockaddr *)&sa, sizeof(sa)) == 0);

	struct sockaddr_in dst;
	memset(&dst, 0, sizeof(dst));
	dst.sin_family = AF_INET;
	dst.sin_addr.s_addr = ip4(192, 168, 10, 1);
	dst.sin_port = net_htons(8083);
	cap_reset();
	assert(connect(s_cli, (const struct sockaddr *)&dst, sizeof(dst)) == -EINPROGRESS);
	assert(cap_count == 1);
	struct tcp_hdr *syn = (struct tcp_hdr *)(cap_ring[0].data + IPv4_HDR_LEN);
	uint32_t syn_seq = net_ntohl(syn->seq);

	/* Peer refuses with RST+ACK. */
	inject_tcp(ip4(192, 168, 10, 1), 8083, fake_iface.ip_addr, 50012, TCP_RST | TCP_ACK, 0,
		   syn_seq + 1, 0, NULL, 0);

	struct pollfd pfd = {.fd = s_cli, .events = POLLIN | POLLOUT, .revents = 0};
	rc = poll(&pfd, 1, 0);
	assert(rc == 1);
	assert((pfd.revents & POLLERR) != 0);
	assert((pfd.revents & POLLIN) != 0);
	assert((pfd.revents & POLLOUT) != 0);

	/* Async connect refusal observed via select(writefds) must set wfds. */
	fd_set wfds;
	FD_ZERO(&wfds);
	FD_SET(s_cli, &wfds);
	rc = select(s_cli + 1, NULL, &wfds, NULL, &tv);
	assert(rc == 1);
	assert(FD_ISSET(s_cli, &wfds) != 0);
	closesocket(s_cli);

	/* 7b. poll() reports POLLIN on a listening socket with pending accept. */
	int s_srv = socket(AF_INET, SOCK_STREAM, 0);
	assert(s_srv >= 0);
	sa.sin_port = net_htons(50013);
	assert(bind(s_srv, (const struct sockaddr *)&sa, sizeof(sa)) == 0);
	assert(listen(s_srv, 4) == 0);

	pfd.fd = s_srv;
	pfd.events = POLLIN;
	pfd.revents = 0;
	assert(poll(&pfd, 1, 0) == 0);

	/* Complete passive 3-way handshake from peer. */
	cap_reset();
	inject_tcp(ip4(192, 168, 10, 1), 40001, fake_iface.ip_addr, 50013, TCP_SYN, 7000, 0, 4096,
		   NULL, 0);
	assert(cap_count == 1);
	struct tcp_hdr *synack = (struct tcp_hdr *)(cap_ring[0].data + IPv4_HDR_LEN);
	uint32_t srv_isn = net_ntohl(synack->seq);
	inject_tcp(ip4(192, 168, 10, 1), 40001, fake_iface.ip_addr, 50013, TCP_ACK, 7001,
		   srv_isn + 1, 4096, NULL, 0);

	pfd.revents = 0;
	rc = poll(&pfd, 1, 0);
	assert(rc == 1);
	assert((pfd.revents & POLLIN) != 0);

	int s_acc = accept(s_srv, NULL, NULL);
	assert(s_acc >= 0);
	/* Tear down s_acc synchronously on the host (no timer thread advances ticks). */
	inject_tcp(ip4(192, 168, 10, 1), 40001, fake_iface.ip_addr, 50013, TCP_RST, 7001, 0, 0,
		   NULL, 0);
	closesocket(s_acc);
	closesocket(s_srv);

	puts("  socket poll/select bugs OK");
}

/* ---- Batch 2 & 3 Tests ------------------------------------------------- */

/* P1: Half-close data sent in TCP_CLOSE_WAIT must be ACKed and retired. */
static void test_tcp_close_wait_half_close_ack(void)
{
	struct tcp_sock *s = tcp_new();
	assert(s != NULL);
	assert(tcp_bind(s, 0, 50020) == NET_ERR_OK);

	uint32_t peer = ip4(192, 168, 10, 1);
	assert(tcp_connect(s, peer, 8090) == NET_ERR_OK);
	uint32_t our_isn = s->snd_una;

	inject_tcp(peer, 8090, fake_iface.ip_addr, 50020, TCP_SYN | TCP_ACK, 3000, our_isn + 1,
		   1024, NULL, 0);
	assert(s->state == TCP_ESTABLISHED);

	/* Peer closes its side -> we enter CLOSE_WAIT. */
	inject_tcp(peer, 8090, fake_iface.ip_addr, 50020, TCP_FIN | TCP_ACK, 3001, our_isn + 1,
		   1024, NULL, 0);
	assert(s->state == TCP_CLOSE_WAIT);

	/* Send data while in CLOSE_WAIT; peer ACKs it. */
	assert(tcp_send(s, "half-close", 10) == NET_ERR_OK);
	assert(!dlist_is_empty(&s->unacked));

	inject_tcp(peer, 8090, fake_iface.ip_addr, 50020, TCP_ACK, 3002, our_isn + 11, 1024, NULL,
		   0);
	assert(s->snd_una == our_isn + 11);
	assert(dlist_is_empty(&s->unacked));

	/* Now close our side -> LAST_ACK -> peer ACKs FIN -> CLOSED with empty unacked. */
	assert(tcp_close(s) == NET_ERR_OK);
	assert(s->state == TCP_LAST_ACK);
	assert(!dlist_is_empty(&s->unacked));

	inject_tcp(peer, 8090, fake_iface.ip_addr, 50020, TCP_ACK, 3002, our_isn + 12, 1024, NULL,
		   0);
	assert(s->state == TCP_CLOSED);
	assert(dlist_is_empty(&s->unacked));

	tcp_remove(s);
	puts("  tcp CLOSE_WAIT ACK + LAST_ACK cleanup OK");
}

/* P1: Dynamic RTT feeds initial rtx_deadline in tcp_unacked_append(), and
 * fast retransmit picks the lowest-seq segment even when unacked is
 * reordered by rtx_deadline. */
static void test_tcp_rto_and_fast_rtx_oldest_seq(void)
{
	struct tcp_sock *s = tcp_new();
	assert(s != NULL);
	assert(tcp_bind(s, 0, 50021) == NET_ERR_OK);

	uint32_t peer = ip4(192, 168, 10, 1);
	assert(tcp_connect(s, peer, 8091) == NET_ERR_OK);
	uint32_t our_isn = s->snd_una;

	/* Advance 1500 ticks before SYN-ACK so measured RTT > TCP_DATA_RTO_TICKS. */
	kclock_tick_inc(1500);

	inject_tcp(peer, 8091, fake_iface.ip_addr, 50021, TCP_SYN | TCP_ACK, 4000, our_isn + 1,
		   4096, NULL, 0);
	assert(s->state == TCP_ESTABLISHED);
	assert(s->rtt_valid);
	assert(s->rto > TCP_DATA_RTO_TICKS);

	/* First data segment's initial deadline must use sock->rto, not static RTO. */
	eas_tick_t before = eas_tick_get();
	assert(tcp_send(s, "AAAA", 4) == NET_ERR_OK);
	struct tcp_seg *seg_a = dlist_entry(s->unacked.head.next, struct tcp_seg, node);
	assert(seg_a->rtx_deadline - before == s->rto);

	/* Send second segment B, then retransmit A so A moves BEHIND B in
	 * deadline order (B is now head of unacked, A has lower seq). */
	assert(tcp_send(s, "BBBB", 4) == NET_ERR_OK);
	net_lock();
	tcp_seg_retransmit(s, seg_a, eas_tick_get());
	net_unlock();
	struct tcp_seg *head = dlist_entry(s->unacked.head.next, struct tcp_seg, node);
	assert(head != seg_a);

	/* Three bare duplicate ACKs for A's seq must fast-retransmit A, not B. */
	cap_reset();
	for (int i = 0; i < 3; i++) {
		inject_tcp(peer, 8091, fake_iface.ip_addr, 50021, TCP_ACK, 4001, our_isn + 1, 4096,
			   NULL, 0);
	}
	assert(cap_count == 1);
	struct tcp_hdr *rtx = (struct tcp_hdr *)(cap_ring[0].data + IPv4_HDR_LEN);
	assert(net_ntohl(rtx->seq) == our_isn + 1);

	/* Verify unacked remains strictly sorted by ascending rtx_deadline. */
	struct tcp_seg *prev_seg = NULL;
	struct tcp_seg *cur_seg;
	dlist_for_each_entry(&s->unacked, cur_seg, struct tcp_seg, node) {
		if (prev_seg != NULL)
			assert(!CLOCK_EXPIRED(cur_seg->rtx_deadline, prev_seg->rtx_deadline));
		prev_seg = cur_seg;
	}

	tcp_remove(s);
	puts("  tcp dynamic RTO + fast-rtx oldest-seq OK");
}

/* P1: Peer MSS option must be clamped to [68, CONFIG_TCP_MSS]. */
static void test_tcp_mss_clamping(void)
{
	uint32_t peer = ip4(192, 168, 10, 1);

	struct tcp_sock *s1 = tcp_new();
	assert(tcp_bind(s1, 0, 50022) == NET_ERR_OK);
	assert(tcp_connect(s1, peer, 8092) == NET_ERR_OK);
	inject_tcp_mss(peer, 8092, fake_iface.ip_addr, 50022, TCP_SYN | TCP_ACK, 5000,
		       s1->snd_una + 1, 4096, 9000, NULL, 0);
	assert(s1->snd_mss == CONFIG_TCP_MSS);
	tcp_remove(s1);

	struct tcp_sock *s2 = tcp_new();
	assert(tcp_bind(s2, 0, 50023) == NET_ERR_OK);
	assert(tcp_connect(s2, peer, 8093) == NET_ERR_OK);
	inject_tcp_mss(peer, 8093, fake_iface.ip_addr, 50023, TCP_SYN | TCP_ACK, 6000,
		       s2->snd_una + 1, 4096, 16, NULL, 0);
	assert(s2->snd_mss == 68u);
	tcp_remove(s2);

	puts("  tcp MSS clamping OK");
}

/* P1: Out-of-order receive queue must sort and splice across 32-bit wrap. */
static uint8_t ooo_buf[32];
static size_t ooo_got;

static bool ooo_recv_cb(void *arg, struct tcp_sock *sock, struct nbuf *nb, uint32_t src_ip,
			uint16_t src_port)
{
	(void)arg;
	(void)sock;
	(void)src_ip;
	(void)src_port;
	assert(ooo_got + nb->len <= sizeof(ooo_buf));
	memcpy(ooo_buf + ooo_got, nb->payload, nb->len);
	ooo_got += nb->len;
	nbuf_free(nb);
	return true;
}

static void test_tcp_ooo_wraparound(void)
{
	struct tcp_sock *s = tcp_new();
	assert(tcp_bind(s, 0, 50024) == NET_ERR_OK);
	tcp_recv(s, ooo_recv_cb, NULL);
	ooo_got = 0;

	uint32_t peer = ip4(192, 168, 10, 1);
	assert(tcp_connect(s, peer, 8094) == NET_ERR_OK);
	/* Peer ISN near 0xFFFFFFFF so payload wraps through 0. */
	inject_tcp(peer, 8094, fake_iface.ip_addr, 50024, TCP_SYN | TCP_ACK, 0xFFFFFFF0u,
		   s->snd_una + 1, 4096, NULL, 0);
	assert(s->rcv_nxt == 0xFFFFFFF1u);

	/* Deliver out of order: chunk 3 (wrapped to 0x00000001), chunk 2
	 * (0xFFFFFFF9, crosses 0), then chunk 1 (0xFFFFFFF1). */
	inject_tcp(peer, 8094, fake_iface.ip_addr, 50024, TCP_ACK, 0x00000001u, s->snd_nxt, 4096,
		   "33333333", 8);
	inject_tcp(peer, 8094, fake_iface.ip_addr, 50024, TCP_ACK, 0xFFFFFFF9u, s->snd_nxt, 4096,
		   "22222222", 8);
	assert(ooo_got == 0);
	inject_tcp(peer, 8094, fake_iface.ip_addr, 50024, TCP_ACK, 0xFFFFFFF1u, s->snd_nxt, 4096,
		   "11111111", 8);

	assert(ooo_got == 24);
	assert(memcmp(ooo_buf, "111111112222222233333333", 24) == 0);
	assert(s->rcv_nxt == 0x00000009u);

	tcp_remove(s);
	puts("  tcp OOO 32-bit wraparound OK");
}

/* P1: IPv4 fragments must be dropped; /32 netmask must not treat unicast as broadcast. */
static void test_ipv4_frag_and_bcast(void)
{
	int s = socket(AF_INET, SOCK_DGRAM, 0);
	assert(s >= 0);
	struct sockaddr_in sa;
	memset(&sa, 0, sizeof(sa));
	sa.sin_family = AF_INET;
	sa.sin_port = net_htons(50030);
	assert(bind(s, (const struct sockaddr *)&sa, sizeof(sa)) == 0);

	/* Fragmented IPv4 packet (MF set) carrying UDP to port 50030 -> must drop. */
	struct nbuf *nb = nbuf_alloc(NET_NBUF_HEADROOM, IPv4_HDR_LEN + UDP_HDR_LEN + 4);
	struct ipv4_hdr *ip = nbuf_put(nb, IPv4_HDR_LEN + UDP_HDR_LEN + 4);
	memset(ip, 0, IPv4_HDR_LEN + UDP_HDR_LEN + 4);
	ip->ver_ihl = (4u << 4) | 5u;
	ip->tot_len = net_htons(IPv4_HDR_LEN + UDP_HDR_LEN + 4);
	ip->frag_off = net_htons(IPv4_FLAG_MF);
	ip->ttl = 64;
	ip->proto = IPv4_PROTO_UDP;
	ip->src = ip4(192, 168, 10, 1);
	ip->dst = fake_iface.ip_addr;
	ip->chksum = net_chksum_ip(ip, IPv4_HDR_LEN);
	struct udp_hdr *uh = (struct udp_hdr *)((uint8_t *)ip + IPv4_HDR_LEN);
	uh->src_port = net_htons(40010);
	uh->dst_port = net_htons(50030);
	uh->len = net_htons(UDP_HDR_LEN + 4);

	net_lock();
	ipv4_input(nb, &fake_iface);
	net_unlock();

	struct pollfd pfd = {.fd = s, .events = POLLIN, .revents = 0};
	assert(poll(&pfd, 1, 0) == 0);
	closesocket(s);

	/* /32 interface: unicast own IP is NOT broadcast. */
	struct net_if slash32;
	memset(&slash32, 0, sizeof(slash32));
	slash32.ip_addr = ip4(10, 0, 0, 1);
	slash32.netmask = ip4(255, 255, 255, 255);
	assert(!ipv4_is_broadcast(&slash32, slash32.ip_addr));
	assert(ipv4_is_broadcast(&slash32, 0xFFFFFFFFu));

	puts("  ipv4 fragment drop + /32 broadcast OK");
}

/* P1 & P3: per-socket RX queue cap prevents one unread socket from starving
 * others; SO_ERROR is 0 on fresh socket; closesocket() on listener returns 0. */
static void test_socket_isolation_and_options(void)
{
	int s_fresh = socket(AF_INET, SOCK_STREAM, 0);
	assert(s_fresh >= 0);
	int err = -1;
	socklen_t elen = sizeof(err);
	assert(getsockopt(s_fresh, SOL_SOCKET, SO_ERROR, &err, &elen) == 0);
	assert(err == 0);
	assert(closesocket(s_fresh) == 0);

	int s_srv = socket(AF_INET, SOCK_STREAM, 0);
	assert(s_srv >= 0);
	struct sockaddr_in sa;
	memset(&sa, 0, sizeof(sa));
	sa.sin_family = AF_INET;
	sa.sin_port = net_htons(50031);
	assert(bind(s_srv, (const struct sockaddr *)&sa, sizeof(sa)) == 0);
	assert(listen(s_srv, 4) == 0);
	assert(closesocket(s_srv) == 0);

	int s1 = socket(AF_INET, SOCK_DGRAM, 0);
	int s2 = socket(AF_INET, SOCK_DGRAM, 0);
	assert(s1 >= 0 && s2 >= 0);
	sa.sin_port = net_htons(50032);
	assert(bind(s1, (const struct sockaddr *)&sa, sizeof(sa)) == 0);
	sa.sin_port = net_htons(50033);
	assert(bind(s2, (const struct sockaddr *)&sa, sizeof(sa)) == 0);

	/* Flood s1 beyond CONFIG_NET_SOCKET_RXQ without reading. */
	for (int i = 0; i < CONFIG_NET_SOCKET_RXQ + 4; i++) {
		struct nbuf *nb = nbuf_alloc(NET_NBUF_HEADROOM, UDP_HDR_LEN + 2);
		struct udp_hdr *uh = nbuf_put(nb, UDP_HDR_LEN + 2);
		uh->src_port = net_htons(41000);
		uh->dst_port = net_htons(50032);
		uh->len = net_htons(UDP_HDR_LEN + 2);
		uh->chksum = 0;
		net_lock();
		udp_input(nb, &fake_iface, ip4(192, 168, 10, 1), fake_iface.ip_addr);
		net_unlock();
	}

	/* s2 must still receive its datagram cleanly. */
	struct nbuf *nb = nbuf_alloc(NET_NBUF_HEADROOM, UDP_HDR_LEN + 3);
	struct udp_hdr *uh = nbuf_put(nb, UDP_HDR_LEN + 3);
	uh->src_port = net_htons(41001);
	uh->dst_port = net_htons(50033);
	uh->len = net_htons(UDP_HDR_LEN + 3);
	uh->chksum = 0;
	memcpy((uint8_t *)uh + UDP_HDR_LEN, "ok!", 3);
	net_lock();
	udp_input(nb, &fake_iface, ip4(192, 168, 10, 1), fake_iface.ip_addr);
	net_unlock();

	char buf[8];
	assert(recv(s2, buf, sizeof(buf)) == 3);
	assert(memcmp(buf, "ok!", 3) == 0);

	closesocket(s1);
	closesocket(s2);
	puts("  socket per-socket rxq isolation + SO_ERROR + listen close OK");
}

/* P3: Optimized native-endian checksum must match naive RFC 1071 reference
 * across all alignments, lengths, and odd-length nbuf chains. */
static uint16_t ref_chksum(const uint8_t *p, uint16_t len)
{
	uint32_t sum = 0;
	for (uint16_t i = 0; i + 1u < len; i += 2u)
		sum += (uint16_t)(((uint16_t)p[i] << 8) | p[i + 1u]);
	if (len & 1u)
		sum += (uint16_t)((uint16_t)p[len - 1u] << 8);
	while (sum >> 16)
		sum = (sum & 0xFFFFu) + (sum >> 16);
	return net_htons((uint16_t)(~sum));
}

static void test_checksum_equivalence(void)
{
	uint8_t data[1520];
	for (size_t i = 0; i < sizeof(data); i++)
		data[i] = (uint8_t)((i * 73u + 19u) & 0xFFu);

	/* Test every alignment 0..7 and lengths 0..64 + larger frames. */
	static const uint16_t extra_lens[] = {127, 128, 129, 511, 512, 1459, 1460, 1500};
	for (unsigned int off = 0; off < 8; off++) {
		for (uint16_t len = 0; len <= 64; len++)
			assert(net_chksum(data + off, len) == ref_chksum(data + off, len));
		for (size_t k = 0; k < sizeof(extra_lens) / sizeof(extra_lens[0]); k++) {
			uint16_t len = extra_lens[k];
			assert(net_chksum(data + off, len) == ref_chksum(data + off, len));
		}
	}

	/* Odd-length chained nbuf vs flat buffer for UDP checksum. */
	struct nbuf *a = nbuf_alloc(0, 13);
	struct nbuf *b = nbuf_alloc(0, 19);
	struct nbuf *c = nbuf_alloc(0, 11);
	memcpy(nbuf_put(a, 13), data, 13);
	memcpy(nbuf_put(b, 19), data + 13, 19);
	memcpy(nbuf_put(c, 11), data + 32, 11);
	nbuf_cat(a, b);
	nbuf_cat(a, c);

	struct nbuf *flat = nbuf_alloc(0, 43);
	memcpy(nbuf_put(flat, 43), data, 43);

	uint32_t s_ip = ip4(192, 168, 10, 10);
	uint32_t d_ip = ip4(192, 168, 10, 1);
	assert(net_chksum_udp(a, s_ip, d_ip, 43) == net_chksum_udp(flat, s_ip, d_ip, 43));
	assert(net_chksum_tcp(a, s_ip, d_ip, 43) == net_chksum_tcp(flat, s_ip, d_ip, 43));

	nbuf_free(a);
	nbuf_free(flat);
	puts("  checksum native-endian equivalence OK");
}

int main(void)
{
	puts("=== test_net (host) ===");
	net_env_init();
	test_nbuf_put_headroom_bounds();
	test_tcp_split_tail_flags();
	test_tcp_persist_probe_queued_fin();
	test_icmp_unreach_bounds_and_bcast();
	test_tcp_syn_sent_bad_ack_rst_direction();
	test_socket_poll_and_select_bugs();
	test_tcp_close_wait_half_close_ack();
	test_tcp_rto_and_fast_rtx_oldest_seq();
	test_tcp_mss_clamping();
	test_tcp_ooo_wraparound();
	test_ipv4_frag_and_bcast();
	test_socket_isolation_and_options();
	test_checksum_equivalence();
	puts("test_net: ALL PASSED");
	return 0;
}
