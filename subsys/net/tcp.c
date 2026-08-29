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
 * carrying its own deadline and retry count.  A single per-socket
 * timer ( @c rtx_deadline ) tracks the earliest segment deadline;
 * @c tcp_tmr fires it, retransmits all expired segments via
 * @c dev_output (the frame is already complete from the initial
 * send), and re-arms to the next earliest deadline.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <eas/clock.h>
#include <eas/mm.h>

#include <eas/net/err.h>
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

/* Initial sequence number generator.  A monotonic counter mixed with
 * the tick count is good enough for bring-up; a conformant ISN is
 * crypto-stable per RFC 6528. */
static uint32_t tcp_iss_counter;

MEMPOOL_DECLARE(tcp_segs_pool, CONFIG_NET_TCP_SEGPOOL_SIZE, sizeof(struct tcp_seg));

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

/* Re-arm the socket-level timer to the head of the unacked list.
 * The list is kept sorted by rtx_deadline (earliest first), so the
 * head is always the next segment to expire. */
void tcp_rtx_arm(struct tcp_sock *sock)
{
    if (dlist_is_empty(&sock->unacked)) {
        sock->rtx_active = false;
        return;
    }
    struct tcp_seg *first = dlist_entry(sock->unacked.head.next,
                                        struct tcp_seg, node);
    sock->rtx_active  = true;
    sock->rtx_deadline = first->rtx_deadline;
}

static void tcp_rtx_disarm(struct tcp_sock *sock)
{
    sock->rtx_active = false;
}

/* Tear a connection down after an error (peer reset, retransmit
 * failure): flush the tracked and queued segments, disarm the
 * retransmit timer, clear connection state and park the socket in
 * CLOSED.  The PCB itself stays on the global list for its owner to
 * release with tcp_remove().  Caller must hold net_lock. */
void tcp_conn_abort(struct tcp_sock *sock)
{
    if (sock == NULL)
        return;

    struct tcp_seg *seg, *tmp;
    dlist_for_each_entry_safe(&sock->unacked, seg, tmp, struct tcp_seg, node)
        tcp_seg_free(seg);
    dlist_for_each_entry_safe(&sock->unsent, seg, tmp, struct tcp_seg, node)
        tcp_seg_free(seg);

    tcp_ooo_flush(sock);
    tcp_rtx_disarm(sock);
    sock->persist_active = false;
    sock->state = TCP_CLOSED;
    sock->flags &= ~TCP_FLAGS_CONNECTED;
    sock->remote_ip   = 0;
    sock->remote_port = 0;
}

/* Retransmit one tracked segment now: bump the retry count, re-arm
 * its deadline with backoff, resend it and re-sort the unacked list
 * (kept deadline-ordered) to match. */
void tcp_seg_retransmit(struct tcp_sock *sock, struct tcp_seg *seg,
                        eas_tick_t now)
{
    bool is_syn = (seg->tcp != NULL && (seg->tcp->flags & TCP_SYN));
    eas_tick_t rto = is_syn ? TCP_SYN_RTO_TICKS
                            : (sock->rtt_valid ? sock->rto : TCP_DATA_RTO_TICKS);

    seg->rtx_retries++;
    uint8_t shift = seg->rtx_retries > 4 ? 4 : seg->rtx_retries;
    seg->rtx_deadline = now + (rto << shift);

    NET_DBG("rtx :%u seq=%u attempt %u\n",
            sock->local_port, net_ntohl(seg->tcp->seq), seg->rtx_retries);

    if (seg->nb != NULL && seg->iface != NULL && seg->iface->dev_output != NULL)
        seg->iface->dev_output(seg->iface->dev, seg->nb->payload, seg->nb->len);

    /* The new deadline may no longer be the earliest: re-sort. */
    struct dlist_node *after = seg->node.next;
    dlist_remove(&seg->node);

    struct tcp_seg *it;
    for (it = dlist_entry(after, struct tcp_seg, node);
         &it->node != &sock->unacked.head;
         it = dlist_entry(it->node.next, struct tcp_seg, node)) {
        if (!CLOCK_EXPIRED(it->rtx_deadline, seg->rtx_deadline))
            break;
    }
    dlist_insert_before(&it->node, &seg->node);
}

static void tcp_rtx_fire(struct tcp_sock *sock)
{
    if (!sock->rtx_active)
        return;

    eas_tick_t now = eas_tick_get();
    struct tcp_seg *seg, *tmp;

    dlist_for_each_entry_safe(&sock->unacked, seg, tmp, struct tcp_seg, node) {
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
                 * timer disarmed, back to CLOSED. */
                tcp_conn_abort(sock);
            }
            return;
        }

        tcp_seg_retransmit(sock, seg, now);
    }

    tcp_rtx_arm(sock);
}

/* ---- Socket lifecycle -------------------------------------------------- */

void tcp_init(void)
{
    dlist_init(&tcp_socks);
    tcp_iss_counter = 0;
    memp_init(TCP_SEGS_POOL);
}

void tcp_tmr(void)
{
    eas_tick_t now = eas_tick_get();
    struct tcp_sock *it, *tmp;
    net_lock();
    /* Safe iteration: tcp_rtx_fire may remove an abandoned listener
     * child once its retransmits are exhausted. */
    dlist_for_each_entry_safe(&tcp_socks, it, tmp, struct tcp_sock, list_node) {
        /* Zero-window persist probe: nudge the peer for a window
         * update while data sits queued. */
        if (it->persist_active && CLOCK_EXPIRED(it->persist_deadline, now)) {
            if (dlist_is_empty(&it->unsent)) {
                it->persist_active = false;
            } else {
                tcp_send_persist_probe(it);
                it->persist_deadline = now + TCP_PERSIST_RTO_TICKS;
            }
        }

        if (!it->rtx_active)
            continue;
        if (!CLOCK_EXPIRED(it->rtx_deadline, now))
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
    sock->snd_mss = CONFIG_NET_TCP_MSS;
    sock->state = TCP_CLOSED;
    return sock;
}

void tcp_remove(struct tcp_sock *sock)
{
    if (sock == NULL)
        return;
    tcp_rtx_disarm(sock);
    tcp_ooo_flush(sock);
    struct tcp_seg *seg, *tmp;
    dlist_for_each_entry_safe(&sock->unacked, seg, tmp, struct tcp_seg, node)
        tcp_seg_free(seg);
    dlist_for_each_entry_safe(&sock->unsent, seg, tmp, struct tcp_seg, node)
        tcp_seg_free(seg);

    /* A listener going away: drop the parent back-pointer of every
     * child it forked so none of them dangles at freed memory. */
    struct tcp_sock *it;
    dlist_for_each_entry(&tcp_socks, it, struct tcp_sock, list_node) {
        if (it->parent == sock)
            it->parent = NULL;
    }

    if (dlist_node_in_list(&sock->list_node))
        dlist_remove(&sock->list_node);
    eas_free(sock);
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

    if (port == 0) {
        port = net_ephemeral_port();
        if (port == 0)
            return NET_ERR_USE;
    } else {
        if (tcp_port_in_use(port, ip))
            return NET_ERR_USE;
    }

    sock->local_ip   = ip;
    sock->local_port = port;
    dlist_append(&tcp_socks, &sock->list_node);
    return NET_ERR_OK;
}

net_err_t tcp_listen(struct tcp_sock *sock, uint32_t ip, uint16_t port)
{
    net_err_t err = tcp_bind(sock, ip, port);
    if (err != NET_ERR_OK)
        return err;
    sock->state = TCP_LISTEN;
    return NET_ERR_OK;
}

void tcp_accept(struct tcp_sock *sock, tcp_accept_fn accept, void *arg)
{
    if (sock == NULL)
        return;
    sock->accept = accept;
    sock->arg    = arg;
}

net_err_t tcp_connect(struct tcp_sock *sock, uint32_t ip, uint16_t port)
{
    if (sock == NULL)
        return NET_ERR_ARG;
    if (sock->local_port == 0)
        return NET_ERR_VAL; /* must be bound first */

    sock->remote_ip   = ip;
    sock->remote_port = port;

    /* Active open: pick our ISN, send SYN, move to SYN_SENT. */
    net_err_t err = tcp_send_con_sync(sock);
    if (err != NET_ERR_OK) {
        sock->remote_ip   = 0;
        sock->remote_port = 0;
    }
    return err;
}

void tcp_disconnect(struct tcp_sock *sock)
{
    if (sock == NULL)
        return;
    sock->remote_ip   = 0;
    sock->remote_port = 0;
    sock->flags &= ~TCP_FLAGS_CONNECTED;
}

void tcp_recv(struct tcp_sock *sock, tcp_recv_fn recv, void *arg)
{
    if (sock == NULL)
        return;
    sock->recv = recv;
    sock->arg  = arg;
}
