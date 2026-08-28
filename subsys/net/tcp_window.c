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

#include <stdint.h>

#include <eas/dlist.h>

#include "tcp.h"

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
void tcp_window_ack(struct tcp_sock *sock, uint32_t ack_no)
{
    if (TCP_SEQ_LT(ack_no, sock->snd_una) || TCP_SEQ_LT(sock->snd_nxt, ack_no))
        return;

    struct tcp_seg *seg, *tmp;
    dlist_for_each_entry_safe(&sock->unacked, seg, tmp, struct tcp_seg, node) {
        uint32_t seg_end = net_ntohl(seg->tcp->seq) + seg->len;
        if (TCP_SEQ_LEQ(seg_end, ack_no))
            tcp_seg_free(seg);
    }

    sock->snd_una = ack_no;
    tcp_rtx_arm(sock);
}
