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
#include <eas/mm.h>

#include "tcp.h"
#include "debug.h"

static void tcp_rtt_update(struct tcp_sock *sock, eas_tick_t rtt);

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
 * isn + 1).  Called at active open and at listener-fork time.  Also
 * opens the out-of-order receive queue. */
void tcp_window_init(struct tcp_sock *sock, uint32_t isn)
{
    sock->snd_una = isn;
    sock->snd_nxt = isn;
    dlist_init(&sock->unacked);
    dlist_init(&sock->unsent);
    dlist_init(&sock->ooo);
}

/* Seed the window state from a handshake segment (SYN or SYN-ACK):
 * the receive-window left edge sits just past the peer's ISN, and
 * the peer's advertised window becomes snd_wnd with snd_wl1/snd_wl2
 * recorded so later reordered segments cannot overwrite it.  @p
 * seg_ack is 0 for a bare SYN (it carries no usable ack); @p seg_mss
 * is the peer's MSS option (0 keeps our configured default). */
void tcp_window_seed(struct tcp_sock *sock, uint32_t seg_seq, uint32_t seg_ack,
                     uint32_t seg_wnd, uint16_t seg_mss)
{
    sock->rcv_nxt = seg_seq + 1u;
    sock->snd_wnd = seg_wnd;
    sock->snd_wl1 = seg_seq;
    sock->snd_wl2 = seg_ack;
    if (seg_mss != 0)
        sock->snd_mss = seg_mss;
}

/* Caller must hold net_lock.  Acknowledge @p len bytes ending at
 * rcv_nxt and hand the payload to the recv callback (freed when
 * nobody listens).  Consumes @p nb. */
static void tcp_deliver(struct tcp_sock *sock, struct nbuf *nb,
                        uint32_t seg_end)
{
    sock->rcv_nxt = seg_end;
    NET_DBG("rcv :%u in-order rcv_nxt -> %u\n",
            sock->local_port, sock->rcv_nxt);
    tcp_send_untracked_ctl(sock->local_ip, sock->local_port,
                           sock->remote_ip, sock->remote_port,
                           TCP_ACK, sock->snd_nxt, sock->rcv_nxt,
                           tcp_window_advertise(sock), NULL);
    if (sock->recv != NULL)
        sock->recv(sock->arg, sock, nb, sock->remote_ip, sock->remote_port);
    else
        nbuf_free(nb);
}

/* Free every buffered out-of-order segment. */
void tcp_ooo_flush(struct tcp_sock *sock)
{
    struct tcp_ooo_entry *e, *tmp;
    dlist_for_each_entry_safe(&sock->ooo, e, tmp, struct tcp_ooo_entry, node) {
        nbuf_free(e->nb);
        eas_free(e);
    }
    dlist_init(&sock->ooo);
}

/* Caller must hold net_lock.  Deliver queued segments that the
 * advance of rcv_nxt just unblocked. */
static void tcp_ooo_drain(struct tcp_sock *sock)
{
    struct tcp_ooo_entry *e;

    while (!dlist_is_empty(&sock->ooo)) {
        e = dlist_entry(sock->ooo.head.next, struct tcp_ooo_entry, node);
        if (e->seq != sock->rcv_nxt)
            break;

        struct nbuf *nb = e->nb;
        uint32_t seg_end = e->seq + e->len;
        dlist_remove(&e->node);
        eas_free(e);
        tcp_deliver(sock, nb, seg_end);
    }
}

/* Caller must hold net_lock.  Buffer a future segment (sorted by
 * sequence, bounded by CONFIG_NET_TCP_OOO_QUEUE, overlaps dropped).
 * Consumes @p nb on success; on failure the caller frees it. */
static bool tcp_ooo_queue(struct tcp_sock *sock, uint32_t seg_seq,
                          struct nbuf *nb, uint16_t len)
{
    struct tcp_ooo_entry *e, *prev = NULL;
    unsigned int count = 0;

    dlist_for_each_entry(&sock->ooo, e, struct tcp_ooo_entry, node) {
        if (e->seq == seg_seq)
            return false; /* already buffered */
        if (e->seq > seg_seq)
            break;
        prev = e;
        count++;
    }
    if (count >= CONFIG_NET_TCP_OOO_QUEUE)
        return false;

    /* Overlap with the preceding/following entry: drop. */
    if (prev != NULL && prev->seq + prev->len > seg_seq)
        return false;
    if (&e->node != &sock->ooo.head && seg_seq + len > e->seq)
        return false;

    struct tcp_ooo_entry *new = eas_malloc(sizeof(*new));
    if (new == NULL)
        return false;
    new->nb  = nb;
    new->seq = seg_seq;
    new->len = len;

    if (prev != NULL)
        dlist_insert_after(&prev->node, &new->node);
    else
        dlist_prepend(&sock->ooo, &new->node);
    return true;
}

/* Consume an inbound data segment: in-order payload is acknowledged
 * and delivered (splicing any out-of-order segments the advance
 * unblocks), future payload is buffered, old payload is re-acked and
 * dropped.  Consumes @p nb in every case. */
void tcp_window_recv(struct tcp_sock *sock, uint32_t seg_seq, struct nbuf *nb)
{
    uint32_t len = nb->len;

    if (len == 0) {
        nbuf_free(nb);
        return;
    }

    if (seg_seq == sock->rcv_nxt) {
        tcp_deliver(sock, nb, seg_seq + len);
        tcp_ooo_drain(sock);
        return;
    }

    if (TCP_SEQ_LT(seg_seq, sock->rcv_nxt)) {
        /* Old or duplicated payload: nothing to buffer -- re-ack so
         * the peer's retransmission stops. */
        NET_DBG("rcv :%u duplicate seq=%u (rcv_nxt=%u), re-ack\n",
                sock->local_port, seg_seq, sock->rcv_nxt);
        tcp_send_untracked_ctl(sock->local_ip, sock->local_port,
                               sock->remote_ip, sock->remote_port,
                               TCP_ACK, sock->snd_nxt, sock->rcv_nxt,
                               tcp_window_advertise(sock), NULL);
        nbuf_free(nb);
        return;
    }

    /* Future payload: hold it until the gap fills.  Either way,
     * answer with the current left edge (a dup ack from the peer's
     * point of view -- its fast retransmit will fill our gap). */
    bool queued = tcp_ooo_queue(sock, seg_seq, nb, len);
    if (!queued)
        nbuf_free(nb);
    NET_DBG("rcv :%u out-of-order seq=%u expected=%u, %s\n",
            sock->local_port, seg_seq, sock->rcv_nxt,
            queued ? "queued" : "dropped");
    tcp_send_untracked_ctl(sock->local_ip, sock->local_port,
                           sock->remote_ip, sock->remote_port,
                           TCP_ACK, sock->snd_nxt, sock->rcv_nxt,
                           tcp_window_advertise(sock), NULL);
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
        bool grew = seg_wnd > sock->snd_wnd;
        sock->snd_wnd = seg_wnd;
        sock->snd_wl1 = seg_seq;
        sock->snd_wl2 = seg_ack;
        if (grew)
            tcp_send_flush_unsent(sock); /* peer opened the window */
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

    /* A duplicate ack acknowledges nothing new: leave snd_una and
     * the retransmit timer alone (re-arming here would point the
     * timer at an already-expired deadline and fire spurious
     * retransmissions).  Count the run instead: the third dup ack in
     * a row means the head segment was likely lost -- fast
     * retransmit it without waiting for its deadline. */
    if (ack_no == sock->snd_una) {
        if (!dlist_is_empty(&sock->unacked) && ++sock->dup_acks >= 3) {
            struct tcp_seg *head = dlist_entry(sock->unacked.head.next,
                                               struct tcp_seg, node);
            NET_DBG("fast rtx :%u seq=%u after %u dup acks\n",
                    sock->local_port, net_ntohl(head->tcp->seq),
                    sock->dup_acks);
            sock->dup_acks = 0;
            tcp_seg_retransmit(sock, head, eas_tick_get());
        }
        return;
    }

    sock->dup_acks = 0; /* fresh ack: reset the dup-ack run */

    struct tcp_seg *seg, *tmp;
    unsigned int retired = 0;
    dlist_for_each_entry_safe(&sock->unacked, seg, tmp, struct tcp_seg, node) {
        uint32_t seg_end = net_ntohl(seg->tcp->seq) + seg->len;
        if (TCP_SEQ_LEQ(seg_end, ack_no)) {
            /* Karn: only segments acked on their first transmission
             * give clean RTT samples. */
            if (seg->rtx_retries == 0)
                tcp_rtt_update(sock, eas_tick_get() - seg->first_tx);
            retired++;
            tcp_seg_free(seg);
        }
    }

    NET_DBG("ack :%u ack=%u una %u -> %u, %u seg(s) retired\n",
            sock->local_port, ack_no, sock->snd_una, ack_no, retired);
    sock->snd_una = ack_no;
    tcp_rtx_arm(sock);

    /* The window just slid: queued data may fit now. */
    tcp_send_flush_unsent(sock);
}

/* RFC 6298 round-trip-time estimation.  @p rtt is a fresh sample in
 * ticks from a segment acked on its first transmission. */
static void tcp_rtt_update(struct tcp_sock *sock, eas_tick_t rtt)
{
    if (!sock->rtt_valid) {
        sock->rtt_valid = true;
        sock->srtt   = rtt;
        sock->rttvar = rtt / 2u;
    } else {
        eas_tick_t diff = (rtt > sock->srtt) ? rtt - sock->srtt
                                             : sock->srtt - rtt;
        /* RTTVAR = 3/4 RTTVAR + 1/4 |SRTT - RTT|; SRTT = 7/8 SRTT +
         * 1/8 RTT. */
        sock->rttvar = (sock->rttvar * 3u + diff) / 4u;
        sock->srtt   = (sock->srtt * 7u + rtt) / 8u;
    }

    /* RTO = SRTT + 4 * RTTVAR, floored at the configured initial RTO
     * and capped so a sudden RTT spike cannot overflow the ticks. */
    sock->rto = sock->srtt + 4u * sock->rttvar;
    if (sock->rto < TCP_DATA_RTO_TICKS)
        sock->rto = TCP_DATA_RTO_TICKS;
    else if (sock->rto > TCP_RTO_MAX_TICKS)
        sock->rto = TCP_RTO_MAX_TICKS;
    NET_DBG("rtt :%u sample=%u srtt=%u rttvar=%u rto=%u\n",
            sock->local_port, rtt, sock->srtt, sock->rttvar, sock->rto);
}

void tcp_window_unacked_append(struct tcp_sock *sock, struct tcp_seg *seg, bool is_syn)
{
    eas_tick_t rto = is_syn ? TCP_SYN_RTO_TICKS : TCP_DATA_RTO_TICKS;
    seg->rtx_retries  = 0;
    seg->first_tx     = eas_tick_get();
    seg->rtx_deadline = seg->first_tx + rto;

    sock->snd_nxt += seg->len;

    struct tcp_seg *it;
    dlist_for_each_entry(&sock->unacked, it, struct tcp_seg, node) {
        if (!CLOCK_EXPIRED(it->rtx_deadline, seg->rtx_deadline))
            break;
    }
    dlist_insert_before(&it->node, &seg->node);

    tcp_rtx_arm(sock);
}
