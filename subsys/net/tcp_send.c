/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief TCP segment output
 *
 * Builds and transmits every outgoing segment: control segments
 * (SYN / SYN-ACK / pure ACKs) and the data-send path.  Segments that
 * need reliability are tracked on the socket's unacked list with a
 * retransmit deadline; the timer itself lives in tcp.c.
 */

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include <eas/clock.h>

#include <eas/net/checksum.h>
#include <eas/net/err.h>
#include <eas/net/ipv4.h>
#include <eas/net/net.h>
#include <eas/net/nbuf.h>
#include <eas/net/net_if.h>
#include <eas/net/prot.h>
#include <eas/net/tcp.h>

#include "tcp.h"

static net_err_t tcp_send_payload(struct tcp_sock *sock, uint8_t flags, uint32_t seq, uint32_t ack,
                                  struct nbuf *nb, struct tcp_seg *seg);
static void tcp_unacked_append(struct tcp_sock *sock, struct tcp_seg *seg, bool is_syn);

/* Active open: send the SYN and move to SYN_SENT. */
net_err_t tcp_send_con_sync(struct tcp_sock *sock)
{
    net_err_t ret = tcp_send_tracked_ctl(sock, TCP_SYN, sock->snd_una, 0);
    if (ret == NET_ERR_OK) {
        sock->state = TCP_SYN_SENT;
        sock->flags |= TCP_FLAGS_CONNECTED;
    }

    return ret;
}

/* Send a control segment that needs no retransmission tracking
 * (pure ACKs). */
net_err_t tcp_send_untracked_ctl(struct tcp_sock *sock, uint8_t flags, uint32_t seq, uint32_t ack)
{
    struct nbuf *nb = nbuf_alloc(NET_NBUF_HEADROOM, 0);
    if (nb == NULL)
        return NET_ERR_MEM;
    net_err_t ret = tcp_send_payload(sock, flags, seq, ack, nb, NULL);
    if (ret != NET_ERR_OK)
        nbuf_free(nb);
    return ret;
}

/* Send a control segment tracked for retransmission (SYN, SYN-ACK,
 * later FIN). */
net_err_t tcp_send_tracked_ctl(struct tcp_sock *sock, uint8_t flags, uint32_t seq, uint32_t ack)
{
    struct tcp_seg *seg = tcp_seg_alloc();
    if (seg == NULL)
        return NET_ERR_MEM;

    /* SYN and FIN each consume one sequence number. */
    seg->len = (flags & (TCP_SYN | TCP_FIN)) ? 1u : 0u;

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

/* Build the TCP header around the payload already in @p nb and hand
 * the frame to IPv4.  When @p seg is given, record the egress
 * interface and header position for later retransmits. */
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
    tcp->window    = net_htons(tcp_window_advertise(sock));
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

/* Send @p data on an established connection.  Splits it into
 * MSS-sized segments, transmits each and tracks it for
 * retransmission.  Flow control is not implemented yet: segments go
 * out regardless of the peer's advertised window. */
net_err_t tcp_send(struct tcp_sock *sock, const void *data, uint16_t len)
{
    if (sock == NULL || data == NULL)
        return NET_ERR_ARG;
    if (sock->state != TCP_ESTABLISHED)
        return NET_ERR_CONN;
    if (len == 0)
        return NET_ERR_OK;

    const uint8_t *pos = data;
    uint16_t left = len;

    while (left > 0) {
        uint16_t chunk = left > CONFIG_NET_TCP_MSS ? CONFIG_NET_TCP_MSS : left;

        /* Payload first; tcp_send_payload pushes the header. */
        struct nbuf *nb = nbuf_alloc(NET_NBUF_HEADROOM, chunk);
        if (nb == NULL)
            return NET_ERR_MEM;

        void *payload = nbuf_put(nb, chunk);
        if (payload == NULL) {
            nbuf_free(nb);
            return NET_ERR_BUF;
        }
        memcpy(payload, pos, chunk);

        struct tcp_seg *seg = tcp_seg_alloc();
        if (seg == NULL) {
            nbuf_free(nb);
            return NET_ERR_MEM;
        }
        seg->nb  = nb;
        seg->len = chunk;

        /* seg holds one reference; the TX path consumes another. */
        nbuf_ref(seg->nb);
        net_err_t err = tcp_send_payload(sock, TCP_ACK | TCP_PSH, sock->snd_nxt,
                                         sock->rcv_nxt, seg->nb, seg);
        if (err != NET_ERR_OK) {
            nbuf_free(seg->nb);
            tcp_seg_free(seg);
            return err;
        }

        sock->snd_nxt += chunk;
        tcp_unacked_append(sock, seg, false);

        pos  += chunk;
        left -= chunk;
    }

    return NET_ERR_OK;
}
