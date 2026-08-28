/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief TCP segment input
 *
 * Demultiplexes incoming segments by 4-tuple (falling back to a
 * LISTEN socket), drives the handshake state machine and delivers
 * established-connection data to the socket's recv callback,
 * acknowledging as the receive window slides.
 */

#include <stdbool.h>
#include <stdint.h>

#include <eas/dlist.h>

#include <eas/net/checksum.h>
#include <eas/net/err.h>
#include <eas/net/net.h>
#include <eas/net/nbuf.h>
#include <eas/net/net_if.h>
#include <eas/net/prot.h>
#include <eas/net/tcp.h>

#include "tcp.h"
#include "debug.h"

static void tcp_sync_sent_ack(struct tcp_sock *sock, uint32_t seg_seq, uint32_t seg_ack,
                              uint32_t seg_wnd);
static void tcp_simultaneous_open_ack(struct tcp_sock *sock, uint32_t seg_seq, uint32_t seg_wnd);
static void tcp_handle_listen(struct tcp_sock *listener, uint8_t flags, uint32_t src_ip,
                              uint16_t src_port, uint32_t seg_seq, uint32_t seg_wnd);
static bool tcp_handle_state(struct tcp_sock *sock, uint8_t flags, uint32_t seg_seq,
                             uint32_t seg_ack, uint32_t seg_wnd, struct nbuf *nb,
                             uint16_t hdr_len);
static unsigned int tcp_listen_pending(struct tcp_sock *listener);

/* ---- Handshake reactions ----------------------------------------------- */

/* Active open completed: the SYN-ACK is acknowledged, the SYN leaves
 * the unacked list and the connection is established. */
static void tcp_sync_sent_ack(struct tcp_sock *sock, uint32_t seg_seq, uint32_t seg_ack,
                              uint32_t seg_wnd)
{
    if (sock == NULL)
        return;

    /* Seed the send window from the SYN-ACK and record it as the
     * latest window update so older reordered segments cannot
     * overwrite it. */
    sock->snd_wnd = seg_wnd;
    sock->snd_wl1 = seg_seq;
    sock->snd_wl2 = seg_ack;

    sock->snd_una = seg_ack;
    sock->rcv_nxt = seg_seq + 1u;
    sock->state   = TCP_ESTABLISHED;
    tcp_window_ack(sock, seg_ack);

    tcp_send_untracked_ctl(sock, TCP_ACK, sock->snd_nxt, sock->rcv_nxt);
}

/* Simultaneous open: answer an incoming SYN on our SYN_SENT socket
 * with a tracked SYN-ACK of our own. */
static void tcp_simultaneous_open_ack(struct tcp_sock *sock, uint32_t seg_seq, uint32_t seg_wnd)
{
    if (sock == NULL)
        return;

    sock->rcv_nxt = seg_seq + 1u;
    sock->snd_wnd = seg_wnd;
    sock->snd_wl1 = seg_seq;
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
                              uint16_t src_port, uint32_t seg_seq, uint32_t seg_wnd)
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
    /* Seed the send window from the client's SYN (it carries no
     * ack, so snd_wl2 stays zero). */
    child->snd_wnd     = seg_wnd;
    child->snd_wl1     = seg_seq;
    dlist_append(&tcp_socks, &child->list_node);

    net_err_t err = tcp_send_tracked_ctl(child, TCP_SYN | TCP_ACK, child->snd_una, child->rcv_nxt);
    if (err == NET_ERR_OK)
        child->state = TCP_SYN_RCVD;
    else {
        tcp_remove(child);
    }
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

/* ---- State machine ------------------------------------------------------ */

/* State-machine handling.  Active open (SYN_SENT), passive open
 * (SYN_RCVD) and data transfer (ESTABLISHED).  LISTEN sockets never
 * reach here: tcp_input routes them to tcp_handle_listen().
 *
 * @p nb carries the received segment with the TCP header in place.
 * The in-order data path strips the header and hands ownership to
 * the recv callback, returning true so the caller does not free it;
 * every other path leaves the buffer with the caller.  Caller must
 * hold net_lock.  @p sock is not referenced after a child-discard
 * path removes it. */
static bool tcp_handle_state(struct tcp_sock *sock, uint8_t flags, uint32_t seg_seq,
                             uint32_t seg_ack, uint32_t seg_wnd, struct nbuf *nb,
                             uint16_t hdr_len)
{
    switch (sock->state) {
    case TCP_SYN_SENT:
        /* Expect SYN-ACK from the server. */
        if ((flags & TCP_SYN) && (flags & TCP_ACK) && seg_ack == sock->snd_nxt) {
            tcp_sync_sent_ack(sock, seg_seq, seg_ack, seg_wnd);
        } else if ((flags & TCP_SYN) && !(flags & TCP_ACK)) {
            tcp_simultaneous_open_ack(sock, seg_seq, seg_wnd);
        }
        break;

    case TCP_SYN_RCVD:
        /* Expect the ACK to our SYN-ACK. */
        if ((flags & TCP_ACK) && seg_ack == sock->snd_nxt) {
            sock->snd_una = seg_ack;
            sock->state   = TCP_ESTABLISHED;
            tcp_window_ack(sock, seg_ack);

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
            if (sock->parent != NULL) {
                /* Handshake failed on a listener's child: discard the
                 * child entirely; the parent listener keeps serving
                 * new connections.  tcp_remove() frees whatever is
                 * still outstanding. */
                tcp_remove(sock);
            } else {
                struct tcp_seg *seg, *tmp;
                dlist_for_each_entry_safe(&sock->unacked, seg, tmp, struct tcp_seg, node)
                    tcp_seg_free(seg);
                tcp_rtx_arm(sock);
                sock->state = TCP_LISTEN;
            }
        }

        break;

    case TCP_ESTABLISHED: {
        /* Send-window bookkeeping first, then ACK processing (the
         * slide retires acknowledged segments). */
        tcp_window_update(sock, seg_seq, seg_ack, seg_wnd);
        if (flags & TCP_ACK)
            tcp_window_ack(sock, seg_ack);

        /* In-order data: advance rcv_nxt, acknowledge, and hand the
         * payload to the recv callback (which owns the nbuf from
         * here).  Out-of-order segments are dropped -- no reorder
         * queue yet; the peer retransmits. */
        uint16_t payload_len = (uint16_t)(nb->len - hdr_len);
        if (payload_len > 0 && seg_seq == sock->rcv_nxt) {
            sock->rcv_nxt += payload_len;
            tcp_send_untracked_ctl(sock, TCP_ACK, sock->snd_nxt, sock->rcv_nxt);

            if (sock->recv != NULL) {
                nbuf_pull(nb, hdr_len);
                sock->recv(sock->arg, sock, nb, sock->remote_ip, sock->remote_port);
                return true;
            }
        }
        break;
    }

    default:
        /* FIN / close handling is a later step.  Acknowledge
         * nothing. */
        break;
    }

    return false;
}

/* ---- Input entry point -------------------------------------------------- */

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
    uint32_t seg_wnd  = net_ntohs(tcp->window);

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
        if (!tcp_handle_state(match, flags, seg_seq, seg_ack, seg_wnd, nb, hdr_len))
            nbuf_free(nb);
    } else if (wild != NULL) {
        tcp_handle_listen(wild, flags, src_ip, src_port, seg_seq, seg_wnd);
        nbuf_free(nb);
    } else {
        /* No socket wants this segment: reply RST if not already a
         * RST.  TODO: send RST (step 7). */
        (void)flags;
        (void)seg_len;
        nbuf_free(nb);
    }
}
