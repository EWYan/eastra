/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief TCP window management
 *
 * Send/receive window bookkeeping for the TCP data path: the window
 * we advertise to the peer, the peer-advertised send window
 * (SND.WND), and the sliding of that window as ACKs arrive -- retiring
 * fully-acknowledged segments from the unacked list.
 *
 * Later steps: throttling sends against snd_wnd, duplicate-ACK fast
 * retransmit and the persist timer.  Today senders transmit without
 * consulting the peer's window.
 */

#include <stdbool.h>
#include <stdint.h>

#include <eas/dlist.h>

#include "tcp.h"
#include "debug.h"

#include <eas/net/net.h>
#include <eas/net/tcp.h>

/* Advertised receive window for @p sock, host byte order.  With no
 * receive buffering yet (payload goes straight to the recv callback)
 * there is nothing that shrinks it, so the window stays fully open. */
uint16_t tcp_window_advertise(const struct tcp_sock *sock)
{
    (void)sock;
    return 0xFFFFu;
}

/* Open the send window at @p isn: the sequence-space edges every
 * connection starts from (SYN occupies isn, so first data byte is
 * isn + 1).  Called at active open and at listener-fork time. */
void tcp_window_init(struct tcp_sock *sock, uint32_t isn)
{
    sock->snd_una = isn;
    sock->snd_nxt = isn;
    dlist_init(&sock->unacked);
    dlist_init(&sock->unsent);
}

/* Seed the window state from a handshake segment (SYN or SYN-ACK):
 * the receive-window left edge sits just past the peer's ISN, and
 * the peer's advertised window becomes snd_wnd with snd_wl1/snd_wl2
 * recorded so later reordered segments cannot overwrite it.  @p
 * seg_ack is 0 for a bare SYN (it carries no usable ack). */
void tcp_window_seed(struct tcp_sock *sock, uint32_t seg_seq, uint32_t seg_ack,
                     uint32_t seg_wnd)
{
    sock->rcv_nxt = seg_seq + 1u;
    sock->snd_wnd = seg_wnd;
    sock->snd_wl1 = seg_seq;
    sock->snd_wl2 = seg_ack;
}

/* Receive-window check and slide: @p seg_seq must sit exactly at
 * the left edge for delivery (no reorder queue yet); accepting it
 * advances the edge.  Returns false for out-of-order segments. */
bool tcp_window_recv(struct tcp_sock *sock, uint32_t seg_seq, struct nbuf *nb)
{
    uint32_t len = nb->len;
    if (len > 0 && seg_seq == sock->rcv_nxt) {
        NET_DBG("rcv :%u in-order len=%u rcv_nxt %u -> %u\n",
                sock->local_port, len, sock->rcv_nxt, sock->rcv_nxt + len);
        sock->rcv_nxt += len;
        return true; /* caller must not free nb */
    }
    if (len > 0)
        NET_DBG("rcv :%u out-of-order seq=%u expected=%u, dropped\n",
                sock->local_port, seg_seq, sock->rcv_nxt);
    return false;
}

/* RFC 9293 SND.WND update: accept the advertised window only from a
 * segment newer than the one that last set it -- a strictly greater
 * sequence number, or the same sequence number carrying an ack at
 * least as new.  Old or reordered segments must not shrink the
 * window.  The handshake seeds snd_wnd/snd_wl1/snd_wl2 directly. */
void tcp_window_update(struct tcp_sock *sock, uint32_t seg_seq, uint32_t seg_ack,
                       uint32_t seg_wnd)
{
    if (TCP_SEQ_LT(sock->snd_wl1, seg_seq) ||
        (sock->snd_wl1 == seg_seq && TCP_SEQ_LEQ(sock->snd_wl2, seg_ack))) {
        NET_DBG("snd :%u peer window %u -> %u\n",
                sock->local_port, sock->snd_wnd, seg_wnd);
        sock->snd_wnd = seg_wnd;
        sock->snd_wl1 = seg_seq;
        sock->snd_wl2 = seg_ack;
    }
}

/* Slide the send window on @p ack_no.  Only ACKs inside
 * [snd_una, snd_nxt] are accepted; anything older is a duplicate
 * (duplicate-ACK handling is a later step) and anything newer is a
 * bogus ack and must not retire data.  Segments fully covered by the
 * ACK leave the unacked list; partial coverage keeps the segment for
 * retransmission.  Re-arms the retransmit timer to whatever is still
 * outstanding. */
void tcp_window_unacked_ack(struct tcp_sock *sock, uint32_t ack_no)
{
    if (TCP_SEQ_LT(ack_no, sock->snd_una) || TCP_SEQ_LT(sock->snd_nxt, ack_no))
        return;

    /* A duplicate ack acknowledges nothing new: leave snd_una and the
     * retransmit timer alone.  Re-arming here would point the timer
     * at an already-expired deadline and fire spurious
     * retransmissions (later, dup-ack counting will drive fast
     * retransmit instead). */
    if (ack_no == sock->snd_una)
        return;

    struct tcp_seg *seg, *tmp;
    unsigned int retired = 0;
    dlist_for_each_entry_safe(&sock->unacked, seg, tmp, struct tcp_seg, node) {
        uint32_t seg_end = net_ntohl(seg->tcp->seq) + seg->len;
        if (TCP_SEQ_LEQ(seg_end, ack_no)) {
            retired++;
            tcp_seg_free(seg);
        }
    }

    NET_DBG("ack :%u ack=%u una %u -> %u, %u seg(s) retired\n",
            sock->local_port, ack_no, sock->snd_una, ack_no, retired);
    sock->snd_una = ack_no;
    tcp_rtx_arm(sock);
}

void tcp_window_unacked_append(struct tcp_sock *sock, struct tcp_seg *seg, bool is_syn)
{
    eas_tick_t rto = is_syn ? TCP_SYN_RTO_TICKS : TCP_DATA_RTO_TICKS;
    seg->rtx_retries  = 0;
    seg->rtx_deadline = eas_tick_get() + rto;

    sock->snd_nxt += seg->len;

    struct tcp_seg *it;
    dlist_for_each_entry(&sock->unacked, it, struct tcp_seg, node) {
        if (!CLOCK_EXPIRED(it->rtx_deadline, seg->rtx_deadline))
            break;
    }
    dlist_insert_before(&it->node, &seg->node);

    tcp_rtx_arm(sock);
}
