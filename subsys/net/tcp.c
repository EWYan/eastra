/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief TCP layer implementation
 *
 * Step 2 adds checksum validation and the passive-open handshake: a
 * socket in LISTEN that receives a SYN replies with SYN-ACK and
 * transitions to SYN_RCVD; the matching ACK then flips it to
 * ESTABLISHED.  Active open (sending SYN from CLOSED) and data
 * transfer are deferred to step 3.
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

#define TCP_SEGS_POOL MEMPOOL_DESC(tcp_segs_pool)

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

static struct tcp_seg *tcp_seg_alloc(void)
{
    struct tcp_seg *seg = memp_alloc(TCP_SEGS_POOL);
    if (seg == NULL)
        return NULL;
    dlist_node_init(&seg->node);
    return seg;
}

static void tcp_seg_free(struct tcp_seg *seg)
{
    if (seg == NULL)
        return;

    if (dlist_node_in_list(&seg->node))
        dlist_remove(&seg->node);

    if(seg->nb != NULL)
        nbuf_free(seg->nb);
    
    memp_free(TCP_SEGS_POOL, seg);
}

void tcp_sync_sent_ack(struct tcp_sock *sock, uint32_t seg_seq, uint32_t seg_ack)
{
    if (sock == NULL || sock->last_sent == NULL)
        return;

    struct tcp_seg *seg = sock->last_sent;

    sock->snd_una = seg_ack;
    sock->rcv_nxt = seg_seq + 1u;
    sock->state   = TCP_ESTABLISHED;
    tcp_seg_free(seg);
    sock->last_sent = NULL;

    tcp_send_untracked_ctl(sock, TCP_ACK, sock->snd_nxt, sock->rcv_nxt);
}

void tcp_simultaneous_open_ack(struct tcp_sock *sock, uint32_t seg_seq)
{    
    if (sock == NULL || sock->last_sent == NULL)
        return;

    sock->rcv_nxt = seg_seq + 1u;
    sock->state   = TCP_SYN_RCVD;
    tcp_send_tracked_ctl(sock, TCP_SYN | TCP_ACK, sock->snd_una, sock->rcv_nxt);
}

void tcp_init(void)
{
    dlist_init(&tcp_socks);
    tcp_iss_counter = 0;
    memp_init(TCP_SEGS_POOL);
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
    return tcp_send_con_sync(sock);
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
    sock->recv     = recv;
    sock->recv_arg = arg;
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
    struct tcp_seg *seg = NULL;
    if (sock->last_sent != NULL) {
        seg = sock->last_sent;
        nbuf_free(seg->nb);
        seg->nb = NULL;
        sock->last_sent = NULL;
    }

    if (seg == NULL) {
        seg = tcp_seg_alloc();
        if (seg == NULL)
            return NET_ERR_MEM;
    }

    seg->nb = nbuf_alloc(NET_NBUF_HEADROOM, 0);
    if (seg->nb == NULL) {
        tcp_seg_free(seg);
        return NET_ERR_MEM;
    }

    /* seg holds one reference; the TX path consumes another. */
    nbuf_ref(seg->nb);
    net_err_t ret = tcp_send_payload(sock, flags, seq, ack, seg->nb, seg);
    if (ret != NET_ERR_OK)
        nbuf_free(seg->nb);  /* drop the TX path's reference on failure */

    if (ret != NET_ERR_OK) {
        seg->nb = NULL;
        tcp_seg_free(seg);
    } else {
        sock->last_sent = seg;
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

    /* Route once: we need the source IP for the TCP checksum, and
     * the same interface is passed to ipv4_output to avoid a second
     * route lookup (mirrors the UDP path). */
    struct net_if *iface = NULL;
    uint32_t src_ip = sock->local_ip;
    if (src_ip == 0) {
        iface = ipv4_route(sock->remote_ip);
        if (iface == NULL) {
            return NET_ERR_RTE;
        }
        src_ip = iface->ip_addr;
    }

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

    dlist_append(&sock->unacked, &seg->node);
    return NET_ERR_OK;
}

__attribute__((unused))
static net_err_t tcp_resend_unacked(struct tcp_sock *sock, uint8_t flags, uint32_t ack, struct tcp_seg *seg)
{
    struct nbuf *nb = seg->nb;
    if (sock == NULL || seg == NULL || nb == NULL || seg->iface == NULL || seg->tcp == NULL)
        return NET_ERR_ARG;

    struct tcp_hdr *tcp = seg->tcp;
    struct net_if *iface = seg->iface;

    tcp->flags = flags;
    tcp->ack   = net_htonl(ack);

    tcp->chksum = net_chksum_tcp(nb, iface->ip_addr, sock->remote_ip, (uint16_t)nb->len);
    nbuf_ref(nb);
    net_err_t err = iface->dev_output(iface->dev, nb->payload, nb->len);
    if (err == NET_ERR_OK)
        nbuf_free(nb);
    return err;
}

/* ---- Input path ------------------------------------------------------ */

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

    /* Find a matching socket.  Prefer a full 4-tuple match; fall back
     * to a LISTEN socket on the destination port. */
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
    if (match == NULL)
        match = wild;

    if (match == NULL) {
        /* No listener: reply RST if not already a RST.  TODO: send
         * RST (step 7). */
        (void)flags;
        nbuf_free(nb);
        return;
    }

    /* State-machine handling.  Passive open (LISTEN / SYN_RCVD) and
     * active open (SYN_SENT); data, FIN, etc. arrive in later steps. */
    switch (match->state) {
    case TCP_SYN_SENT:
        /* Expect SYN-ACK from the server. */
        if ((flags & TCP_SYN) && (flags & TCP_ACK) && seg_ack == match->snd_nxt) {
            tcp_sync_sent_ack(match, seg_seq, seg_ack);
        } else if (flags & TCP_SYN) {
            tcp_simultaneous_open_ack(match, seg_seq);
        }
        break;

    case TCP_LISTEN:
        if (flags & TCP_SYN) {
            /* Commit the remote endpoint, pick our ISN, and reply
             * SYN-ACK. */
            match->remote_ip   = src_ip;
            match->remote_port = src_port;
            match->snd_una     = tcp_new_iss();
            match->snd_nxt     = match->snd_una + 1u;
            match->rcv_nxt     = seg_seq + 1u;
            match->state       = TCP_SYN_RCVD;
            tcp_send_tracked_ctl(match, TCP_SYN | TCP_ACK, match->snd_una, match->rcv_nxt);
        }
        break;

    case TCP_SYN_RCVD:
        /* Expect the ACK to our SYN-ACK. */
        if ((flags & TCP_ACK) && seg_ack == match->snd_nxt) {
            match->snd_una = seg_ack;
            match->state   = TCP_ESTABLISHED;
        } else if (flags & TCP_RST) {
            match->state = TCP_LISTEN;
        }

        if(match->last_sent != NULL) {
            tcp_seg_free(match->last_sent);
            match->last_sent = NULL;
        }

        break;

    default:
        /* Step 2: no data/FIN handling yet.  Acknowledge nothing. */
        break;
    }

    nbuf_free(nb);
}
