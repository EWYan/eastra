/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief TCP layer internal interface
 *
 * Declared in subsys/net (not the public include tree); entries here
 * are only used by other net-subsystem translation units.  The TCP
 * layer is split into tcp.c (sockets, segments, retransmit timer),
 * tcp_recv.c (segment input), tcp_send.c (segment output) and
 * tcp_window.c (window bookkeeping).
 */

#ifndef TCP_INTERNAL_H
#define TCP_INTERNAL_H

#include <stdint.h>

#include <eas/clock.h>
#include <eas/dlist.h>
#include <eas/net/err.h>
#include <eas/net/tcp.h>
#include <eas/net/nbuf.h>

/* One tracked outbound segment (retransmission bookkeeping).  Not
 * part of the public API: applications only see tcp_sock and the
 * send/recv callbacks. */
struct tcp_seg {
    struct dlist_node node;
    struct net_if *iface;
    struct tcp_hdr *tcp;
    struct nbuf *nb;
    uint32_t len;              /**< Sequence-space length: payload bytes,
                                     plus one for SYN and FIN.           */
    eas_tick_t rtx_deadline;   /**< Tick at which the next retransmit fires. */
    uint8_t rtx_retries;       /**< Retransmit attempts so far.             */
    eas_tick_t first_tx;       /**< Tick of the first transmission (RTT
                                     samples; Karn ignores later ones). */
};

/* One buffered out-of-order receive entry: payload ahead of
 * rcv_nxt, held until the gap fills. */
struct tcp_ooo_entry {
    struct dlist_node node;
    struct nbuf *nb;     /**< Payload (header stripped).             */
    uint32_t seq;        /**< Segment sequence number.               */
    uint16_t len;        /**< Payload bytes.                         */
};

void tcp_input(struct nbuf *nb, struct net_if *iface, uint32_t src_ip, uint32_t dst_ip);

bool tcp_port_in_use(uint16_t port, uint32_t ip);

void tcp_tmr(void);

/* ---- Shared configuration --------------------------------------------- */

/* Retransmission timing, shared by the timer (tcp.c) and the send
 * path that stamps deadlines (tcp_send.c). */
#define TCP_SYN_RTO_TICKS    EAS_MS_TO_TICKS(CONFIG_NET_TCP_SYN_RTO_MS)
#define TCP_SYN_MAX_RETRIES  CONFIG_NET_TCP_SYN_RETRIES
#define TCP_DATA_RTO_TICKS   EAS_MS_TO_TICKS(CONFIG_NET_TCP_DATA_RTO_MS)
#define TCP_DATA_MAX_RETRIES CONFIG_NET_TCP_DATA_RETRIES

/* Ceiling for the estimated data RTO (RTT estimation can only raise
 * it up to here). */
#define TCP_RTO_MAX_TICKS    (30u * EAS_TICKS_PER_SEC)

/* Zero-window persist probe cadence. */
#define TCP_PERSIST_RTO_TICKS EAS_MS_TO_TICKS(1000)

/* ---- Sequence-number ordering (RFC 9293) ------------------------------- */

#define TCP_SEQ_LT(a, b)  ((int32_t)((uint32_t)(a) - (uint32_t)(b)) < 0)
#define TCP_SEQ_LEQ(a, b) ((int32_t)((uint32_t)(a) - (uint32_t)(b)) <= 0)

/* ---- tcp.c: sockets, segment pool, retransmit timer -------------------- */

/* Global TCP socket list (demux and backlog walk it). */
extern struct dlist tcp_socks;

uint32_t tcp_new_iss(void);
struct tcp_seg *tcp_seg_alloc(void);

/* Drops any list membership together with the segment's nbuf
 * reference. */
void tcp_seg_free(struct tcp_seg *seg);

/* Re-arm the socket-level retransmit timer to the head of the
 * unacked list. */
void tcp_rtx_arm(struct tcp_sock *sock);

/* Retransmit one tracked segment immediately (bumps the retry
 * counter, re-arms the deadline with backoff, re-sorts the unacked
 * list).  Used by the timer and by fast retransmit. */
void tcp_seg_retransmit(struct tcp_sock *sock, struct tcp_seg *seg,
                        eas_tick_t now);

/* Free every buffered out-of-order segment (socket teardown). */
void tcp_ooo_flush(struct tcp_sock *sock);

/* Drop every tracked/queued segment, disarm the retransmit timer and
 * park the socket in CLOSED (peer reset, retransmit failure).  The
 * PCB stays alive for its owner to release with tcp_remove(). */
void tcp_conn_abort(struct tcp_sock *sock);

/* ---- tcp_send.c: segment output ---------------------------------------- */

/* Transmit queued unsent segments while the peer's advertised window
 * admits them (called when an ack slides snd_una or the peer opens
 * the window).  Data that does not fit waits on the unsent queue;
 * with the window closed, the persist probe cadence is armed. */
void tcp_send_flush_unsent(struct tcp_sock *sock);

/* Zero-window probe: one untracked byte from the head of the unsent
 * queue, forcing the peer to answer with a fresh window. */
void tcp_send_persist_probe(struct tcp_sock *sock);

/* Active open: send the SYN and move to SYN_SENT. */
net_err_t tcp_send_con_sync(struct tcp_sock *sock);

/* Send a control segment that needs no retransmission tracking
 * (pure ACKs, RST).  Endpoints are explicit, so callers need no
 * socket (the RST reply answers from the reversed incoming
 * 4-tuple).  @p wnd is the advertised receive window (0 on a RST).
 * @p nb may be NULL to allocate an empty buffer; otherwise the
 * buffer is reused in place and consumed either way. */
net_err_t tcp_send_untracked_ctl(uint32_t src_ip, uint16_t src_port,
                                 uint32_t dst_ip, uint16_t dst_port,
                                 uint8_t flags, uint32_t seq, uint32_t ack,
                                 uint16_t wnd, struct nbuf *nb);

/* Send a control segment tracked for retransmission (SYN, SYN-ACK,
 * later FIN).  @p opt_mss > 0 appends an MSS option (SYN/SYN-ACK). */
net_err_t tcp_send_tracked_ctl(struct tcp_sock *sock, uint8_t flags, uint32_t seq, uint32_t ack,
                               uint16_t opt_mss);

/* ---- tcp_window.c: send/receive window management ---------------------- */
/* Single writer for the window members of tcp_sock (snd_una, snd_nxt,
 * rcv_nxt, snd_wnd, snd_wl1, snd_wl2): every write happens here. */

/* Open the send window at an ISN (active open, listener fork). */
void tcp_window_init(struct tcp_sock *sock, uint32_t isn);

/* Seed the window state from a handshake segment (SYN or SYN-ACK).
 * @p seg_mss is the peer's MSS option (0 if absent). */
void tcp_window_seed(struct tcp_sock *sock, uint32_t seg_seq, uint32_t seg_ack,
                     uint32_t seg_wnd, uint16_t seg_mss);

/* Consume an inbound data segment: in-order payload is acknowledged
 * and delivered (splicing any out-of-order segments the advance
 * unblocks), future payload is queued, old payload is re-acked and
 * dropped.  Consumes @p nb in every case. */
void tcp_window_recv(struct tcp_sock *sock, uint32_t seg_seq, struct nbuf *nb);

/* Advertised receive window for @p sock, host byte order. */
uint16_t tcp_window_advertise(const struct tcp_sock *sock);

/* Record the window advertised by an incoming segment (RFC 9293
 * SND.WND update, guarded by snd_wl1/snd_wl2 against old segments). */
void tcp_window_update(struct tcp_sock *sock, uint32_t seg_seq, uint32_t seg_ack,
                       uint32_t seg_wnd);

/* Slide the send window on an ACK: retire fully-acknowledged segments
 * from the unacked list, advance snd_una and re-arm the retransmit
 * timer.  ACKs outside [snd_una, snd_nxt] are ignored. */
void tcp_window_unacked_ack(struct tcp_sock *sock, uint32_t ack_no);

void tcp_window_unacked_append(struct tcp_sock *sock, struct tcp_seg *seg, bool is_syn);

#endif /* TCP_INTERNAL_H */
