/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief TCP segment output
 *
 * Builds and transmits every outgoing segment: control segments
 * (SYN / SYN-ACK / pure ACKs / RST) and the data-send path.  Segments
 * that need reliability are tracked on the socket's unacked list with
 * a retransmit deadline; the timer itself lives in tcp.c.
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
#include "debug.h"

/* Build the TCP header around the payload already in @p nb and hand
 * the frame to IPv4.  The endpoints are explicit -- the RST-reply
 * path has no socket at all, it answers from the reversed incoming
 * 4-tuple.  When @p seg is given, record the egress interface and
 * header position for later retransmits. */
static net_err_t tcp_send_payload(struct nbuf *nb, uint8_t flags, uint32_t seq, uint32_t ack,
                                  uint16_t wnd, uint32_t src_ip, uint16_t src_port,
                                  uint32_t dst_ip, uint16_t dst_port, struct tcp_seg *seg)
{
    if (nb == NULL)
        return NET_ERR_ARG;

    struct tcp_hdr *tcp = nbuf_push(nb, TCP_HDR_LEN);
    if (tcp == NULL) {
        return NET_ERR_BUF;
    }

    tcp->src_port  = net_htons(src_port);
    tcp->dst_port  = net_htons(dst_port);
    tcp->seq       = net_htonl(seq);
    tcp->ack       = net_htonl(ack);
    tcp->data_off = (uint8_t)((TCP_HDR_LEN / 4u) << 4);
    tcp->flags     = flags;
    tcp->window    = net_htons(wnd);
    tcp->chksum    = 0;
    tcp->urg_ptr   = 0;

    /* Route once: we need the source IP for the TCP checksum, the
     * egress interface for later retransmits (seg->iface -- rtx
     * silently no-ops without it), and the same interface is passed
     * to ipv4_output to avoid a second route lookup. */
    struct net_if *iface = ipv4_route(dst_ip);
    if (iface == NULL) {
        return NET_ERR_RTE;
    }

    if (src_ip == 0)
        src_ip = iface->ip_addr;

    if (seg != NULL) {
        seg->iface = iface;
        seg->tcp   = tcp;
    }

    tcp->chksum = net_chksum_tcp(nb, src_ip, dst_ip, (uint16_t)nb->len);

    return ipv4_output(nb, src_ip, dst_ip, IPv4_PROTO_TCP, 0, 0, iface);
}

/* Active open: send the SYN and move to SYN_SENT. */
net_err_t tcp_send_con_sync(struct tcp_sock *sock)
{
    NET_DBG("active open :%u -> %08x:%u syn seq=%u\n",
            sock->local_port, net_ntohl(sock->remote_ip), sock->remote_port,
            sock->snd_una);
    net_err_t ret = tcp_send_tracked_ctl(sock, TCP_SYN, sock->snd_una, 0);
    if (ret == NET_ERR_OK) {
        sock->state = TCP_SYN_SENT;
        sock->flags |= TCP_FLAGS_CONNECTED;
    }

    return ret;
}

/* Send a control segment that needs no retransmission tracking
 * (pure ACKs, RST).  Endpoints are explicit, so callers need no
 * socket.  @p wnd is the advertised receive window (0 on a RST).
 * @p nb may be NULL to allocate an empty buffer; otherwise the
 * buffer is reused in place (it must carry TCP_HDR_LEN of headroom;
 * any payload in it becomes part of the segment) and is consumed on
 * success and failure alike. */
net_err_t tcp_send_untracked_ctl(uint32_t src_ip, uint16_t src_port,
                                 uint32_t dst_ip, uint16_t dst_port,
                                 uint8_t flags, uint32_t seq, uint32_t ack,
                                 uint16_t wnd, struct nbuf *nb)
{
    if (nb == NULL) {
        nb = nbuf_alloc(NET_NBUF_HEADROOM, 0);
        if (nb == NULL)
            return NET_ERR_MEM;
    }
    net_err_t ret = tcp_send_payload(nb, flags, seq, ack, wnd,
                                     src_ip, src_port, dst_ip, dst_port, NULL);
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
    net_err_t ret = tcp_send_payload(seg->nb, flags, seq, ack, tcp_window_advertise(sock),
                                     sock->local_ip, sock->local_port,
                                     sock->remote_ip, sock->remote_port, seg);

    if (ret != NET_ERR_OK) {
        /* The TX path returns our reference unconsumed on error, so
         * drop it here; tcp_seg_free() drops seg's own reference. */
        nbuf_free(seg->nb);
        tcp_seg_free(seg);
    } else {
        bool is_syn = (flags & TCP_SYN);
        tcp_window_unacked_append(sock, seg, is_syn);
    }

    return ret;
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
        NET_DBG("send :%u %u bytes seq=%u ack=%u\n",
                sock->local_port, chunk, sock->snd_nxt, sock->rcv_nxt);
        net_err_t err = tcp_send_payload(seg->nb, TCP_ACK | TCP_PSH, sock->snd_nxt,
                                         sock->rcv_nxt, tcp_window_advertise(sock),
                                         sock->local_ip, sock->local_port,
                                         sock->remote_ip, sock->remote_port, seg);
        if (err != NET_ERR_OK) {
            nbuf_free(seg->nb);
            tcp_seg_free(seg);
            return err;
        }

        tcp_window_unacked_append(sock, seg, false);

        pos  += chunk;
        left -= chunk;
    }

    return NET_ERR_OK;
}
