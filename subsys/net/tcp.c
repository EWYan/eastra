/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief TCP core: sockets, segments and the retransmit timer
 *
 * Socket lifecycle (create / bind / listen / connect / remove), the
 * global socket list, the segment pool and the per-socket
 * retransmit timer live here.  Segment input is in tcp_recv.c,
 * segment output -- including the data-send path -- in tcp_send.c,
 * and window bookkeeping in tcp_window.c.
 *
 * Every in-flight segment -- whether a SYN, SYN-ACK, or data
 * segment -- is tracked on the socket's @c unacked list, each
 * carrying its own deadline and retry count (the list is kept
 * sorted by deadline).  @c tcp_tmr drives retransmission of expired
 * segments via @c dev_output (the frame is already complete from
 * the initial send).
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <eas/clock.h>
#include <eas/mm.h>

#include <eas/net/err.h>
#include <eas/net/arp.h>
#include <eas/net/ethernet.h>
#include <eas/net/net.h>
#include <eas/net/nbuf.h>
#include <eas/net/net_if.h>
#include <eas/net/prot.h>
#include <eas/net/tcp.h>

#include "memp.h"
#include "net.h"
#include "tcp.h"
#include "debug.h"

#define TCP_SEGS_POOL MEMPOOL_DESC(tcp_segs_pool)

#define TCP_OOO_POOL MEMPOOL_DESC(tcp_ooo_pool)

/* Initial sequence number generator.  A monotonic counter mixed with
 * the tick count is good enough for bring-up; a conformant ISN is
 * crypto-stable per RFC 6528. */
static uint32_t tcp_iss_counter;

MEMPOOL_DECLARE(tcp_segs_pool, CONFIG_TCP_SEGPOOL_SIZE, sizeof(struct tcp_seg));
/* Static pool for the out-of-order receive queue: its capacity is
 * the queue cap, so exhaustion simply drops the segment (the peer
 * retransmits) -- no heap, no fragmentation, deterministic. */
MEMPOOL_DECLARE(tcp_ooo_pool, CONFIG_TCP_OOO_QUEUE, sizeof(struct tcp_ooo_entry));

uint32_t tcp_new_iss(void)
{
	tcp_iss_counter += 64536u; /* ~ every ISN shift */
	return tcp_iss_counter + (uint32_t)eas_tick_get();
}

struct dlist tcp_socks = DLIST_INIT(tcp_socks);

struct tcp_seg *tcp_seg_alloc(void)
{
	struct tcp_seg *seg = memp_alloc(TCP_SEGS_POOL);
	if (seg == NULL)
		return NULL;
	dlist_node_init(&seg->node);
	seg->nb = NULL;
	seg->iface = NULL;
	seg->tcp = NULL;
	seg->len = 0;
	seg->rtx_retries = 0;
	return seg;
}

/* Drops any list membership together with the segment's nbuf
 * reference. */
void tcp_seg_free(struct tcp_seg *seg)
{
	if (seg == NULL)
		return;

	if (dlist_node_in_list(&seg->node))
		dlist_remove(&seg->node);

	if (seg->nb != NULL)
		nbuf_free(seg->nb);

	memp_free(TCP_SEGS_POOL, seg);
}

/* ---- Retransmit timer ------------------------------------------------- */

/* Retransmission state is fully derived from the unacked list: it is
 * kept sorted by rtx_deadline (earliest first), so a socket has a
 * pending retransmission iff the list is non-empty, and the head is
 * always the next segment to expire. */

/* Release every buffered segment on teardown: the tracked
 * retransmission queues plus the receive-side out-of-order buffer
 * (whose entries live on a different pool and free path).  Shared by
 * tcp_remove/tcp_conn_abort. */
static void tcp_purge_queues(struct tcp_sock *sock)
{
	struct tcp_seg *seg, *tmp;
	dlist_for_each_entry_safe(&sock->unacked, seg, tmp, struct tcp_seg, node) tcp_seg_free(seg);
	dlist_for_each_entry_safe(&sock->unsent, seg, tmp, struct tcp_seg, node) tcp_seg_free(seg);
	tcp_ooo_flush(sock);
}

/* Tear a connection down after an error (peer reset, retransmit
 * failure): flush the tracked and queued segments, clear connection
 * state and park the socket in CLOSED.  The PCB itself stays on the
 * global list for its owner to release with tcp_remove().  Caller
 * must hold net_lock. */
void tcp_conn_abort(struct tcp_sock *sock)
{
	if (sock == NULL)
		return;

	tcp_purge_queues(sock);
	sock->state = TCP_CLOSED;
	sock->flags &= ~TCP_FLAGS_CONNECTED;
	sock->remote_ip = 0;
	sock->remote_port = 0;
}

/* Retransmit one tracked segment now: bump the retry count, re-arm
 * its deadline with backoff, resend it and re-sort the unacked list
 * (kept deadline-ordered) to match. */
void tcp_seg_retransmit(struct tcp_sock *sock, struct tcp_seg *seg, eas_tick_t now)
{
	bool is_syn = (seg->tcp != NULL && (seg->tcp->flags & TCP_SYN));
	eas_tick_t rto =
		is_syn ? TCP_SYN_RTO_TICKS : (sock->rtt_valid ? sock->rto : TCP_DATA_RTO_TICKS);

	seg->rtx_retries++;
	uint8_t shift = seg->rtx_retries > 4 ? 4 : seg->rtx_retries;
	seg->rtx_deadline = now + (rto << shift);

	NET_DBG("rtx :%u seq=%u attempt %u\n", sock->local_port, net_ntohl(seg->tcp->seq),
		seg->rtx_retries);

	/* Only resend frames that actually reached the wire -- and only
	 * the ARP/Ethernet egress needs the test: there, a segment still
	 * parked in an ARP pending queue has no Ethernet header yet
	 * (payload sits IPv4_HDR_LEN below the TCP header, not
	 * IPv4_HDR_LEN + ETH_HDR_LEN; ipv4_output always builds the
	 * minimal 20-byte IP header), and resending it would emit a
	 * headerless IP packet.  Through a raw-IP output (the unit-test
	 * fake, a future PPP link) the frame is complete the moment
	 * ipv4_output succeeds. */
	bool wire_ready = true;
	if (seg->iface->output == arp_output)
		wire_ready = seg->nb->payload == (uint8_t *)seg->tcp - (IPv4_HDR_LEN + ETH_HDR_LEN);

	if (seg->nb != NULL && seg->tcp != NULL && seg->iface != NULL &&
	    seg->iface->dev_output != NULL && wire_ready)
		seg->iface->dev_output(seg->iface->dev, seg->nb->payload, seg->nb->len);

	/* The new deadline may no longer be the earliest: re-sort. */
	struct dlist_node *after = seg->node.next;
	dlist_remove(&seg->node);

	struct tcp_seg *it;
	for (it = dlist_entry(after, struct tcp_seg, node); &it->node != &sock->unacked.head;
	     it = dlist_entry(it->node.next, struct tcp_seg, node)) {
		if (!CLOCK_EXPIRED(it->rtx_deadline, seg->rtx_deadline))
			break;
	}
	dlist_insert_before(&it->node, &seg->node);
}

/* ---- Out-of-order entry pool (recv.c's receive queue) ------------------ */

struct tcp_ooo_entry *tcp_ooo_alloc(void)
{
	return memp_alloc(TCP_OOO_POOL);
}

void tcp_ooo_free(struct tcp_ooo_entry *e)
{
	memp_free(TCP_OOO_POOL, e);
}

/* RFC 6298 round-trip-time estimation.  @p rtt is a fresh sample in
 * ticks from a segment acked on its first transmission.  Lives next
 * to the backoff and RTO selection above: together they are the
 * retransmission-timing policy. */
void tcp_rtt_update(struct tcp_sock *sock, eas_tick_t rtt)
{
	if (!sock->rtt_valid) {
		sock->rtt_valid = true;
		sock->srtt = rtt;
		sock->rttvar = rtt / 2u;
	} else {
		eas_tick_t diff = (rtt > sock->srtt) ? rtt - sock->srtt : sock->srtt - rtt;
		/* RTTVAR = 3/4 RTTVAR + 1/4 |SRTT - RTT|; SRTT = 7/8 SRTT +
		 * 1/8 RTT. */
		sock->rttvar = (sock->rttvar * 3u + diff) / 4u;
		sock->srtt = (sock->srtt * 7u + rtt) / 8u;
	}

	/* RTO = SRTT + 4 * RTTVAR, floored at the configured initial RTO
	 * and capped so a sudden RTT spike cannot overflow the ticks. */
	sock->rto = sock->srtt + 4u * sock->rttvar;
	if (sock->rto < TCP_DATA_RTO_TICKS)
		sock->rto = TCP_DATA_RTO_TICKS;
	else if (sock->rto > TCP_RTO_MAX_TICKS)
		sock->rto = TCP_RTO_MAX_TICKS;
	NET_DBG("rtt :%u sample=%u srtt=%u rttvar=%u rto=%u\n", sock->local_port, rtt, sock->srtt,
		sock->rttvar, sock->rto);
}

static void tcp_rtx_fire(struct tcp_sock *sock)
{
	if (dlist_is_empty(&sock->unacked))
		return;

	eas_tick_t now = eas_tick_get();
	struct tcp_seg *seg, *tmp;

	dlist_for_each_entry_safe(&sock->unacked, seg, tmp, struct tcp_seg, node)
	{
		if (!CLOCK_EXPIRED(seg->rtx_deadline, now))
			break;

		bool is_syn = (seg->tcp != NULL && (seg->tcp->flags & TCP_SYN));
		uint8_t max_retries = is_syn ? TCP_SYN_MAX_RETRIES : TCP_DATA_MAX_RETRIES;

		if (seg->rtx_retries >= max_retries) {
			NET_DBG("rtx: seg seq=%u retries exhausted, giving up\n",
				net_ntohl(seg->tcp->seq));
			tcp_seg_free(seg);
			if (sock->parent != NULL) {
				/* Handshake died on a listener's child: nobody owns
				 * it, so reclaim it.  It would otherwise hold a
				 * backlog slot forever.  tcp_remove() also disarms
				 * the timer and frees the remaining segments. */
				tcp_remove(sock);
			} else {
				/* Same cleanup as a peer reset: everything dropped,
				 * back to CLOSED. */
				tcp_conn_abort(sock);
			}
			return;
		}

		tcp_seg_retransmit(sock, seg, now);
	}
}

/* ---- Socket lifecycle -------------------------------------------------- */

void tcp_init(void)
{
	dlist_init(&tcp_socks);
	tcp_iss_counter = 0;
	memp_init(TCP_SEGS_POOL);
	memp_init(TCP_OOO_POOL);
}

void tcp_tmr(void)
{
	eas_tick_t now = eas_tick_get();
	struct tcp_sock *it, *tmp;
	net_lock();
	/* Safe iteration: tcp_rtx_fire may remove an abandoned listener
	 * child once its retransmits are exhausted. */
	dlist_for_each_entry_safe(&tcp_socks, it, tmp, struct tcp_sock, list_node)
	{
		/* TIME_WAIT expiry: the quiet period after the final ACK is
		 * over, the 4-tuple may be reused.  (The queues are empty in
		 * this state, so persist_deadline is free for it.) */
		if (it->state == TCP_TIME_WAIT && CLOCK_EXPIRED(it->persist_deadline, now)) {
			it->state = TCP_CLOSED;
			it->flags &= ~TCP_FLAGS_CONNECTED;
			NET_DBG("time-wait :%u done, closed\n", it->local_port);
			continue;
		}

		/* Zero-window persist probe: nudge the peer for a window
		 * update while payload waits in the unsent queue. */
		if (!dlist_is_empty(&it->unsent) && CLOCK_EXPIRED(it->persist_deadline, now)) {
			tcp_send_persist_probe(it);
			it->persist_deadline = now + TCP_PERSIST_RTO_TICKS;
		}

		if (dlist_is_empty(&it->unacked))
			continue;
		struct tcp_seg *head = dlist_entry(it->unacked.head.next, struct tcp_seg, node);
		if (!CLOCK_EXPIRED(head->rtx_deadline, now))
			continue;
		tcp_rtx_fire(it);
	}
	net_unlock();
}

struct tcp_sock *tcp_new(void)
{
	struct tcp_sock *sock = eas_calloc(1, sizeof(*sock));
	if (sock == NULL)
		return NULL;
	dlist_node_init(&sock->list_node);
	tcp_window_init(sock, tcp_new_iss());
	sock->snd_mss = CONFIG_TCP_MSS;
	sock->state = TCP_CLOSED;
	return sock;
}

void tcp_remove(struct tcp_sock *sock)
{
	if (sock == NULL)
		return;
	net_lock();
	tcp_purge_queues(sock);

	/* A listener going away: its handshaking children (SYN_RCVD) can
	 * never be claimed anymore -- reclaim them outright.  Established
	 * children are already detached (parent NULL) and keep living. */
	struct tcp_sock *it, *tmp;
	dlist_for_each_entry_safe(&tcp_socks, it, tmp, struct tcp_sock, list_node)
	{
		if (it->parent != sock)
			continue;
		if (it->state == TCP_SYN_RCVD) {
			NET_DBG("listen :%u removed, reclaim handshaking child :%u\n",
				sock->local_port, it->local_port);
			tcp_remove(it);
		} else {
			it->parent = NULL;
		}
	}

	if (dlist_node_in_list(&sock->list_node))
		dlist_remove(&sock->list_node);
	eas_free(sock);
	net_unlock();
}

bool tcp_port_in_use(uint16_t port, uint32_t ip)
{
	struct tcp_sock *it;
	dlist_for_each_entry(&tcp_socks, it, struct tcp_sock, list_node) {
		/* A CLOSED socket holds no connection state: its port may be
		 * reused immediately. */
		if (it->state == TCP_CLOSED)
			continue;
		if (it->local_port == port && (it->local_ip == 0 || ip == 0 || it->local_ip == ip))
			return true;
	}
	return false;
}

net_err_t tcp_bind(struct tcp_sock *sock, uint32_t ip, uint16_t port)
{
	if (sock == NULL)
		return NET_ERR_ARG;
	if (dlist_node_in_list(&sock->list_node))
		return NET_ERR_USE; /* already bound / listening */

	net_lock();
	if (port == 0) {
		port = net_ephemeral_port();
		if (port == 0) {
			net_unlock();
			return NET_ERR_USE;
		}
	} else {
		if (tcp_port_in_use(port, ip)) {
			net_unlock();
			return NET_ERR_USE;
		}
	}

	sock->local_ip = ip;
	sock->local_port = port;
	dlist_append(&tcp_socks, &sock->list_node);
	net_unlock();
	return NET_ERR_OK;
}

net_err_t tcp_listen(struct tcp_sock *sock, uint32_t ip, uint16_t port)
{
	net_err_t err;

	if (sock == NULL)
		return NET_ERR_ARG;

	net_lock();
	/* Bind+listen in one for fresh sockets; an already-bound socket
	 * (application bind()ed first) just flips to LISTEN on its own
	 * endpoints -- rebinding would fail with NET_ERR_USE. */
	if (dlist_node_in_list(&sock->list_node))
		err = NET_ERR_OK; /* already bound */
	else
		err = tcp_bind(sock, ip, port); /* recursive lock */
	if (err == NET_ERR_OK)
		sock->state = TCP_LISTEN;
	net_unlock();
	return err;
}

void tcp_accept(struct tcp_sock *sock, tcp_accept_fn accept, void *arg)
{
	if (sock == NULL)
		return;
	net_lock();
	sock->accept = accept;
	sock->arg = arg;
	net_unlock();
}

net_err_t tcp_connect(struct tcp_sock *sock, uint32_t ip, uint16_t port)
{
	if (sock == NULL)
		return NET_ERR_ARG;
	if (sock->local_port == 0)
		return NET_ERR_VAL; /* must be bound first */

	sock->remote_ip = ip;
	sock->remote_port = port;

	/* Active open: pick our ISN, send SYN, move to SYN_SENT. */
	net_lock();
	net_err_t err = tcp_send_con_sync(sock);
	if (err != NET_ERR_OK) {
		sock->remote_ip = 0;
		sock->remote_port = 0;
	}
	net_unlock();
	return err;
}

void tcp_disconnect(struct tcp_sock *sock)
{
	if (sock == NULL)
		return;
	net_lock();
	sock->remote_ip = 0;
	sock->remote_port = 0;
	sock->flags &= ~TCP_FLAGS_CONNECTED;
	net_unlock();
}

net_err_t tcp_close(struct tcp_sock *sock)
{
	if (sock == NULL)
		return NET_ERR_ARG;

	net_lock();
	/* A close() that had to queue its FIN behind unsent data leaves
	 * TCP_FLAGS_CLOSING set: repeated calls are no-ops until the
	 * FIN is actually on the wire. */
	if (sock->flags & TCP_FLAGS_CLOSING) {
		net_unlock();
		return NET_ERR_OK;
	}

	switch (sock->state) {
		case TCP_ESTABLISHED:
		case TCP_CLOSE_WAIT:
			break; /* closeable: FIN below */

		case TCP_FIN_WAIT_1:
		case TCP_FIN_WAIT_2:
		case TCP_CLOSING:
		case TCP_LAST_ACK:
		case TCP_TIME_WAIT:
			net_unlock();
			return NET_ERR_OK; /* already closing */

		default:
			net_unlock();
			return NET_ERR_CONN; /* no connection to close */
	}

	/* Closing: refuse further application data -- anything queued
	 * behind the FIN could never be delivered. */
	sock->flags |= TCP_FLAGS_CLOSING;

	/* Push out whatever the window admits so the FIN follows the
	 * data. */
	tcp_send_flush_unsent(sock);

	if (dlist_is_empty(&sock->unsent)) {
		/* All data gone (or was never queued): send the FIN tracked
		 * right now, after everything in flight.  The state advances
		 * immediately: FIN_WAIT_1/LAST_ACK mean the FIN is on the
		 * wire. */
		net_err_t err = tcp_send_tracked_ctl(sock, TCP_FIN | TCP_ACK, sock->snd_nxt,
						     sock->rcv_nxt, 0);
		if (err != NET_ERR_OK) {
			net_unlock();
			return err;
		}
		sock->state = (sock->state == TCP_ESTABLISHED) ? TCP_FIN_WAIT_1 : TCP_LAST_ACK;
	} else {
		/* Data still queued (window full): append the FIN behind
		 * it.  The state stays ESTABLISHED/CLOSE_WAIT until the
		 * flush loop actually transmits the FIN -- entering
		 * FIN_WAIT_1/LAST_ACK early would let the next ack
		 * advance us to FIN_WAIT_2/CLOSED with data still
		 * unsent. */
		struct tcp_seg *seg = tcp_seg_alloc();
		if (seg == NULL) {
			net_unlock();
			return NET_ERR_MEM;
		}
		seg->nb = nbuf_alloc(NET_NBUF_HEADROOM, 0);
		if (seg->nb == NULL) {
			tcp_seg_free(seg);
			net_unlock();
			return NET_ERR_MEM;
		}
		seg->len = 1; /* FIN consumes a sequence number */
		seg->flags = TCP_FIN | TCP_ACK;
		dlist_append(&sock->unsent, &seg->node);
	}

	NET_DBG("close :%u -> %s\n", sock->local_port,
		sock->flags & TCP_FLAGS_CLOSING && sock->state != TCP_FIN_WAIT_1 &&
				sock->state != TCP_LAST_ACK
			? "fin queued"
			: (sock->state == TCP_FIN_WAIT_1 ? "fin-wait-1" : "last-ack"));
	net_unlock();
	return NET_ERR_OK;
}

void tcp_recv(struct tcp_sock *sock, tcp_recv_fn recv, void *arg)
{
	if (sock == NULL)
		return;
	net_lock();
	sock->recv = recv;
	sock->arg = arg;
	net_unlock();
}
