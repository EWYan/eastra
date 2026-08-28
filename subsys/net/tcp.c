/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief TCP layer implementation
 *
 * Provides the three-way handshake (active and passive open) with
 * per-segment retransmission.  Every in-flight segment -- whether a
 * SYN, SYN-ACK, or data segment -- is tracked on the socket's
 * @c unacked list, each carrying its own deadline and retry count.
 * A single per-socket timer ( @c rtx_deadline ) tracks the earliest
 * segment deadline; @c tcp_tmr fires it, retransmits all expired
 * segments via @c dev_output (the frame is already complete from the
 * initial send), and re-arms to the next earliest deadline.
 *
 * Data transfer and four-way close are deferred to subsequent steps.
 */

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <eas/clock.h>
#include <eas/mm.h>
#include <eas/sys/printk.h>

#include <eas/net/checksum.h>
#include <eas/net/err.h>
#include <eas/net/ipv4.h>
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

#define TCP_SYN_RTO_TICKS    EAS_MS_TO_TICKS(CONFIG_NET_TCP_SYN_RTO_MS)
#define TCP_SYN_MAX_RETRIES  CONFIG_NET_TCP_SYN_RETRIES
#define TCP_DATA_RTO_TICKS   EAS_MS_TO_TICKS(CONFIG_NET_TCP_DATA_RTO_MS)
#define TCP_DATA_MAX_RETRIES CONFIG_NET_TCP_DATA_RETRIES

/* Initial sequence number generator.  A monotonic counter mixed with
 * the tick count is good enough for bring-up; a conformant ISN is
 * crypto-stable per RFC 6528. */
static uint32_t tcp_iss_counter;

MEMPOOL_DECLARE(tcp_segs_pool, CONFIG_NET_TCP_SEGPOOL_SIZE, sizeof(struct tcp_seg));

static uint32_t tcp_new_iss(void)
{
    tcp_iss_counter += 64536u; /* ~ every ISN shift */
    return tcp_iss_counter + (uint32_t)eas_tick_get();
}

static struct dlist tcp_socks = DLIST_INIT(tcp_socks);

static net_err_t tcp_send_payload(struct tcp_sock *sock, uint8_t flags, uint32_t seq, uint32_t ack, struct nbuf *nb, struct tcp_seg *seg);
static net_err_t tcp_send_untracked_ctl(struct tcp_sock *sock, uint8_t flags, uint32_t seq, uint32_t ack);
static net_err_t tcp_send_tracked_ctl(struct tcp_sock *sock, uint8_t flags, uint32_t seq, uint32_t ack);
static net_err_t tcp_send_con_sync(struct tcp_sock *sock);
static void tcp_sync_sent_ack(struct tcp_sock *sock, uint32_t seg_seq, uint32_t seg_ack);
static void tcp_simultaneous_open_ack(struct tcp_sock *sock, uint32_t seg_seq);
static void tcp_handle_listen(struct tcp_sock *listener, uint8_t flags, uint32_t src_ip,
                              uint16_t src_port, uint32_t seg_seq);
static void tcp_handle_state(struct tcp_sock *sock, uint8_t flags,
                        uint32_t seg_seq, uint32_t seg_ack);
static void tcp_rtx_arm(struct tcp_sock *sock);
static void tcp_rtx_disarm(struct tcp_sock *sock);
static void tcp_rtx_fire(struct tcp_sock *sock);
static void tcp_unacked_append(struct tcp_sock *sock, struct tcp_seg *seg, bool is_syn);
static void tcp_unacked_ack(struct tcp_sock *sock, uint32_t ack_no);
static unsigned int tcp_listen_pending(struct tcp_sock *listener);

static struct tcp_seg *tcp_seg_alloc(void)
{
    struct tcp_seg *seg = memp_alloc(TCP_SEGS_POOL);
    if (seg == NULL)
        return NULL;
    dlist_node_init(&seg->node);
    seg->nb = NULL;
    seg->iface = NULL;
    seg->tcp = NULL;
    seg->rtx_retries = 0;
    return seg;
}

static void tcp_seg_free(struct tcp_seg *seg)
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
static void tcp_rtx_arm(struct tcp_sock *sock)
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

/* Insert @p seg into the unacked list sorted by rtx_deadline (earliest
 * at head).  Arms the timer if the new seg becomes the head. */
static void tcp_unacked_append(struct tcp_sock *sock, struct tcp_seg *seg, bool is_syn)
{
    eas_tick_t rto = is_syn ? TCP_SYN_RTO_TICKS : TCP_DATA_RTO_TICKS;
    seg->rtx_retries  = 0;
    seg->rtx_deadline = eas_tick_get() + rto;

    struct tcp_seg *it;
    dlist_for_each_entry(&sock->unacked, it, struct tcp_seg, node) {
        if (!CLOCK_EXPIRED(it->rtx_deadline, seg->rtx_deadline))
            break;
    }
    dlist_insert_before(&it->node, &seg->node);

    tcp_rtx_arm(sock);
}

/* Remove and free all segments that are fully acknowledged by
 * @p ack_no.  For handshake segments (SYN / SYN-ACK), a single seg
 * is on the list and any matching ACK clears it.  For data segments
 * the comparison would check sequence ranges; data transfer is not
 * implemented yet so any ACK that reaches here clears the list.
 * Re-arms the timer afterwards. */
static void tcp_unacked_ack(struct tcp_sock *sock, uint32_t ack_no)
{
    (void)ack_no;
    struct tcp_seg *seg, *tmp;
    dlist_for_each_entry_safe(&sock->unacked, seg, tmp, struct tcp_seg, node)
        tcp_seg_free(seg);
    tcp_rtx_arm(sock);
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
        eas_tick_t rto = is_syn ? TCP_SYN_RTO_TICKS : TCP_DATA_RTO_TICKS;

        if (seg->rtx_retries >= max_retries) {
            tcp_seg_free(seg);
            sock->state = TCP_CLOSED;
            if (sock->parent != NULL) {
                /* Handshake died on a listener's child: nobody owns
                 * it, so reclaim it.  It would otherwise hold a
                 * backlog slot forever.  tcp_remove() also disarms
                 * the timer and frees the remaining segments. */
                tcp_remove(sock);
            } else {
                tcp_rtx_disarm(sock);
            }
            return;
        }

        seg->rtx_retries++;
        seg->rtx_deadline = now + rto;

        NET_DBG("rtx_fire: retransmitting seg seq=%u, retries=%u\n",
                net_ntohl(seg->tcp->seq), seg->rtx_retries);

        if (seg->nb != NULL && seg->iface != NULL && seg->iface->dev_output != NULL)
            seg->iface->dev_output(seg->iface->dev, seg->nb->payload, seg->nb->len);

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

    tcp_rtx_arm(sock);
}

void tcp_sync_sent_ack(struct tcp_sock *sock, uint32_t seg_seq, uint32_t seg_ack)
{
    if (sock == NULL)
        return;

    sock->snd_una = seg_ack;
    sock->rcv_nxt = seg_seq + 1u;
    sock->state   = TCP_ESTABLISHED;
    tcp_unacked_ack(sock, seg_ack);

    tcp_send_untracked_ctl(sock, TCP_ACK, sock->snd_nxt, sock->rcv_nxt);
}

void tcp_simultaneous_open_ack(struct tcp_sock *sock, uint32_t seg_seq)
{
    if (sock == NULL)
        return;

    sock->rcv_nxt = seg_seq + 1u;
    net_err_t err = tcp_send_tracked_ctl(sock, TCP_SYN | TCP_ACK, sock->snd_una, sock->rcv_nxt);
    if (err == NET_ERR_OK)
        sock->state = TCP_SYN_RCVD;
}

/* Passive open: a SYN reached a LISTEN socket.  Fork a child that
 * owns the client's 4-tuple, records @p listener as its parent, and
 * answers with a SYN-ACK (tracked for retransmission).  Ignores
 * non-SYN segments; drops the SYN silently when the listener is at
 * its backlog limit or the child cannot be created.  Caller must
 * hold net_lock. */
static void tcp_handle_listen(struct tcp_sock *listener, uint8_t flags, uint32_t src_ip,
                              uint16_t src_port, uint32_t seg_seq)
{
    if (listener == NULL || !(flags & TCP_SYN))
        return;

    if (tcp_listen_pending(listener) >= CONFIG_NET_TCP_BACKLOG) {
        /* At capacity: drop the SYN silently.  An RST would make
         * well-behaved clients fail immediately; dropping lets them
         * retry once a slot frees up. */
        NET_DBG("tcp_handle_listen: backlog full, dropping SYN\n");
        return;
    }

    /* Fork a new socket so the LISTEN socket stays available for
     * further connections.  The child inherits the local endpoint
     * and recv callback. */
    struct tcp_sock *child = tcp_new();
    if (child == NULL)
        return;

    child->local_ip   = listener->local_ip;
    child->local_port = listener->local_port;
    child->parent     = listener;
    child->recv       = listener->recv;
    child->arg        = listener->arg;
    child->remote_ip  = src_ip;
    child->remote_port = src_port;
    child->snd_una     = tcp_new_iss();
    child->snd_nxt     = child->snd_una + 1u;
    child->rcv_nxt     = seg_seq + 1u;
    dlist_append(&tcp_socks, &child->list_node);

    net_err_t err = tcp_send_tracked_ctl(child, TCP_SYN | TCP_ACK, child->snd_una, child->rcv_nxt);
    if (err == NET_ERR_OK)
        child->state = TCP_SYN_RCVD;
    else {
        tcp_remove(child);
    }
}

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
    dlist_init(&sock->unacked);
    dlist_init(&sock->unsent);
    return sock;
}

void tcp_remove(struct tcp_sock *sock)
{
    if (sock == NULL)
        return;
    tcp_rtx_disarm(sock);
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
        if (it->local_port == port && (it->local_ip == 0 || ip == 0 || it->local_ip == ip))
            return true;
    }
    return false;
}

/* Caller must hold net_lock.  Number of a listener's children still
 * attached: connections still handshaking, plus established ones the
 * listener's accept callback has not claimed (none is registered, or
 * the callback keeps ownership tied to the listener).  This is the
 * population bounded by CONFIG_NET_TCP_BACKLOG.  Children are
 * detached (parent cleared) when handed to the accept callback. */
static unsigned int tcp_listen_pending(struct tcp_sock *listener)
{
    unsigned int pending = 0;
    struct tcp_sock *it;
    dlist_for_each_entry(&tcp_socks, it, struct tcp_sock, list_node) {
        if (it->parent == listener)
            pending++;
    }
    return pending;
}

net_err_t tcp_bind(struct tcp_sock *sock, uint32_t ip, uint16_t port)
{
    if (sock == NULL)
        return NET_ERR_ARG;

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
    sock->snd_una = tcp_new_iss();
    sock->snd_nxt = sock->snd_una + 1u;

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

/* ---- Output path ----------------------------------------------------- */

static net_err_t tcp_send_con_sync(struct tcp_sock *sock)
{
    net_err_t ret = tcp_send_tracked_ctl(sock, TCP_SYN, sock->snd_una, 0);
    if (ret == NET_ERR_OK) {
        sock->state = TCP_SYN_SENT;
        sock->flags |= TCP_FLAGS_CONNECTED;
    }

    return ret;
}

static net_err_t tcp_send_untracked_ctl(struct tcp_sock *sock, uint8_t flags, uint32_t seq, uint32_t ack)
{
    struct nbuf *nb = nbuf_alloc(NET_NBUF_HEADROOM, 0);
    if (nb == NULL)
        return NET_ERR_MEM;
    net_err_t ret = tcp_send_payload(sock, flags, seq, ack, nb, NULL);
    if (ret != NET_ERR_OK)
        nbuf_free(nb);
    return ret;
}

net_err_t tcp_send_tracked_ctl(struct tcp_sock *sock, uint8_t flags, uint32_t seq, uint32_t ack)
{
    struct tcp_seg *seg = tcp_seg_alloc();
    if (seg == NULL)
        return NET_ERR_MEM;

    seg->nb = nbuf_alloc(NET_NBUF_HEADROOM, 0);
    if (seg->nb == NULL) {
        tcp_seg_free(seg);
        return NET_ERR_MEM;
    }

    /* seg holds one reference; the TX path consumes another. */
    nbuf_ref(seg->nb);
    net_err_t ret = tcp_send_payload(sock, flags, seq, ack, seg->nb, seg);

    if (ret != NET_ERR_OK) {
        /* The TX path returns our reference unconsumed on error, so
         * drop it here; tcp_seg_free() drops seg's own reference. */
        nbuf_free(seg->nb);
        tcp_seg_free(seg);
    } else {
        bool is_syn = (flags & TCP_SYN);
        tcp_unacked_append(sock, seg, is_syn);
    }

    return ret;
}

static net_err_t tcp_send_payload(struct tcp_sock *sock, uint8_t flags, uint32_t seq, uint32_t ack,
                                 struct nbuf *nb, struct tcp_seg *seg)
{
    if (nb == NULL)
        return NET_ERR_ARG;

    struct tcp_hdr *tcp = nbuf_push(nb, TCP_HDR_LEN);
    if (tcp == NULL) {
        return NET_ERR_BUF;
    }

    tcp->src_port  = net_htons(sock->local_port);
    tcp->dst_port  = net_htons(sock->remote_port);
    tcp->seq       = net_htonl(seq);
    tcp->ack       = net_htonl(ack);
    tcp->data_off = (uint8_t)((TCP_HDR_LEN / 4u) << 4);
    tcp->flags     = flags;
    tcp->window    = net_htons(0xFFFFu); /* no flow control yet */
    tcp->chksum    = 0;
    tcp->urg_ptr   = 0;

    /* Route once: we need the source IP for the TCP checksum, the
     * egress interface for later retransmits (seg->iface -- rtx
     * silently no-ops without it), and the same interface is passed
     * to ipv4_output to avoid a second route lookup. */
    struct net_if *iface = ipv4_route(sock->remote_ip);
    if (iface == NULL) {
        return NET_ERR_RTE;
    }

    uint32_t src_ip = sock->local_ip;
    if (src_ip == 0)
        src_ip = iface->ip_addr;

    if (seg != NULL) {
        seg->iface = iface;
        seg->tcp   = tcp;
    }

    tcp->chksum = net_chksum_tcp(nb, src_ip, sock->remote_ip, (uint16_t)nb->len);

    return ipv4_output(nb, src_ip, sock->remote_ip, IPv4_PROTO_TCP, 0, 0, iface);
}

__attribute__((unused))
static net_err_t tcp_send_unsent(struct tcp_sock *sock, uint8_t flags, struct tcp_seg *seg)
{
    if (sock == NULL || seg == NULL || seg->nb == NULL)
        return NET_ERR_ARG;

    nbuf_ref(seg->nb);
    net_err_t err = tcp_send_payload(sock, flags, sock->snd_nxt, sock->rcv_nxt, seg->nb, seg);
    if (err != NET_ERR_OK) {
        nbuf_free(seg->nb);
        return err;
    }

    sock->snd_nxt += (uint32_t)seg->nb->len;

    tcp_unacked_append(sock, seg, false);
    return NET_ERR_OK;
}

/* ---- Input path ------------------------------------------------------ */

/* State-machine handling.  Passive open (SYN_RCVD) and active open
 * (SYN_SENT); data, FIN, etc. arrive in later steps.  LISTEN sockets
 * never reach here: tcp_input routes them to tcp_handle_listen().
 * Caller must hold net_lock.  @p sock is not referenced after a
 * child-discard path removes it. */
static void tcp_handle_state(struct tcp_sock *sock, uint8_t flags,
                        uint32_t seg_seq, uint32_t seg_ack)
{
    switch (sock->state) {
    case TCP_SYN_SENT:
        /* Expect SYN-ACK from the server. */
        if ((flags & TCP_SYN) && (flags & TCP_ACK) && seg_ack == sock->snd_nxt) {
            tcp_sync_sent_ack(sock, seg_seq, seg_ack);
        } else if ((flags & TCP_SYN) && !(flags & TCP_ACK)) {
            tcp_simultaneous_open_ack(sock, seg_seq);
        }
        break;

    case TCP_SYN_RCVD:
        /* Expect the ACK to our SYN-ACK. */
        if ((flags & TCP_ACK) && seg_ack == sock->snd_nxt) {
            sock->snd_una = seg_ack;
            sock->state   = TCP_ESTABLISHED;
            tcp_unacked_ack(sock, seg_ack);

            /* Handshake complete: hand the child to its listener's
             * accept callback.  Detach first so the connection stops
             * counting against the backlog and outlives the
             * listener.  Save parent: the callback may remove the
             * listener (or the child) itself. */
            struct tcp_sock *parent = sock->parent;
            if (parent != NULL) {
                sock->parent = NULL;
                if (parent->accept != NULL)
                    parent->accept(parent->arg, parent, sock);
            }
        } else if (flags & TCP_RST) {
            tcp_unacked_ack(sock, 0);
            if (sock->parent != NULL) {
                /* Handshake failed on a listener's child: discard the
                 * child entirely; the parent listener keeps serving
                 * new connections. */
                tcp_remove(sock);
            } else {
                sock->state = TCP_LISTEN;
            }
        }

        break;

    default:
        /* Step 2: no data/FIN handling yet.  Acknowledge nothing. */
        break;
    }
}

void tcp_input(struct nbuf *nb, struct net_if *iface, uint32_t src_ip, uint32_t dst_ip)
{
    if (nb == NULL || iface == NULL) {
        nbuf_free(nb);
        return;
    }

    if (nb->len < TCP_HDR_LEN) {
        nbuf_free(nb);
        return;
    }

    struct tcp_hdr *tcp = nbuf_data(nb, 0);
    if (tcp == NULL) {
        nbuf_free(nb);
        return;
    }

    uint16_t src_port = net_ntohs(tcp->src_port);
    uint16_t dst_port = net_ntohs(tcp->dst_port);
    uint8_t flags     = tcp->flags;
    uint32_t seg_seq  = net_ntohl(tcp->seq);
    uint32_t seg_ack  = net_ntohl(tcp->ack);

    /* Header length (in bytes) from the data-off field. */
    uint16_t hdr_len = (uint16_t)((tcp->data_off >> 4) * 4u);
    if (hdr_len < TCP_HDR_LEN || hdr_len > nb->len) {
        nbuf_free(nb);
        return;
    }

    uint16_t seg_len = (uint16_t)(nb->len - hdr_len);
    if (flags & (TCP_SYN | TCP_FIN))
        seg_len++; /* SYN/FIN consume one sequence number */

    /* Verify checksum. */
    if (net_chksum_tcp(nb, src_ip, dst_ip, (uint16_t)nb->len) != 0) {
        nbuf_free(nb);
        return;
    }

    /* Find a matching socket.  Prefer a full 4-tuple match: an
     * existing connection or a handshake in progress, handled by
     * the state machine.  Otherwise fall back to a LISTEN socket
     * on the destination port: a new connection request, handled
     * by the listener path. */
    struct tcp_sock *match = NULL;
    struct tcp_sock *wild  = NULL;
    struct tcp_sock *it;
    dlist_for_each_entry(&tcp_socks, it, struct tcp_sock, list_node) {
        if (it->local_port != dst_port)
            continue;
        if (it->local_ip != 0 && it->local_ip != dst_ip)
            continue;
        if (it->remote_port == src_port && it->remote_ip == src_ip) {
            match = it;
            break;
        }
        if (wild == NULL && it->state == TCP_LISTEN)
            wild = it;
    }

    if (match != NULL) {
        tcp_handle_state(match, flags, seg_seq, seg_ack);
    } else if (wild != NULL) {
        tcp_handle_listen(wild, flags, src_ip, src_port, seg_seq);
    } else {
        /* No socket wants this segment: reply RST if not already a
         * RST.  TODO: send RST (step 7). */
        (void)flags;
    }

    nbuf_free(nb);
}
