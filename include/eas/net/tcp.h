/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief TCP (Transmission Control Protocol) layer
 *
 * Provides a callback-based raw API mirroring the UDP layer: each TCP
 * socket (protocol control block) is bound to a local port and an
 * optional remote endpoint; incoming segments are demultiplexed by the
 * 4-tuple and dispatched to a registered @c recv callback.
 *
 * This header currently exposes the socket lifecycle and the receive
 * callback.  The send path and the full TCP state machine (SYN /
 * handshake / FIN / retransmit) are added in subsequent steps.
 */

#ifndef NET_TCP_H
#define NET_TCP_H

#include <stdint.h>

#include <eas/dlist.h>
#include <eas/net/err.h>

#ifdef __cplusplus
extern "C" {
#endif

struct nbuf;
struct net_if;
struct tcp_sock;

/** TCP socket states (RFC 9293). */
enum tcp_state {
    TCP_CLOSED = 0,
    TCP_LISTEN,
    TCP_SYN_SENT,
    TCP_SYN_RCVD,
    TCP_ESTABLISHED,
    TCP_FIN_WAIT_1,
    TCP_FIN_WAIT_2,
    TCP_CLOSE_WAIT,
    TCP_CLOSING,
    TCP_LAST_ACK,
    TCP_TIME_WAIT,
};

/** TCP socket flags. */
#define TCP_FLAGS_CONNECTED 0x01u

#include <eas/clock.h>

/**
 * @brief Receive callback invoked when a segment arrives for @p sock.
 *
 * @param arg       User argument set via @c tcp_recv().
 * @param sock      The socket that received the segment.
 * @param nb        Segment payload (TCP header already stripped).
 *                  The callback owns @p nb and must free it.
 * @param src_ip    Source IPv4 (network byte order).
 * @param src_port  Source port (host byte order).
 */
typedef void (*tcp_recv_fn)(void *arg, struct tcp_sock *sock, struct nbuf *nb, uint32_t src_ip,
                            uint16_t src_port);

/**
 * @brief Accept callback invoked when a listener's child completes
 * its handshake.
 *
 * Runs in net-thread context (under the core net lock).  @p newsock
 * is already detached from @p listener: it no longer counts against
 * the listen backlog and outlives the listener.  The callback takes
 * ownership of @p newsock and eventually releases it with
 * tcp_remove().
 */
typedef void (*tcp_accept_fn)(void *arg, struct tcp_sock *listener, struct tcp_sock *newsock);
struct tcp_seg{
    struct dlist_node node;
    struct net_if *iface;
    struct tcp_hdr *tcp;
    struct nbuf *nb;
    eas_tick_t rtx_deadline;  /**< Tick at which the next retransmit fires. */
    uint8_t rtx_retries;      /**< Retransmit attempts so far.             */
};

struct tcp_sock {
    struct dlist_node list_node; /**< Global TCP socket list.              */
    uint32_t local_ip;           /**< Bound local IP (0 = any).            */
    uint16_t local_port;         /**< Bound local port (host byte order).  */
    uint32_t remote_ip;          /**< Connected remote IP (0 = none).      */
    uint16_t remote_port;        /**< Connected remote port.               */
    uint8_t state;               /**< enum tcp_state.                      */
    uint8_t flags;               /**< TCP_FLAGS_*.                         */
    /* One shared callback argument per socket: accept and recv are
     * never live on the same socket (accept fires on listeners,
     * recv on connections), and children inherit the listener's
     * recv/arg at fork time.  The accept callback may overwrite
     * newsock->arg when taking ownership of a connection. */
    void *arg;                   /**< Callback argument.                   */

    /* Listener-only: invoked when a forked child completes its
     * handshake (SYN_RCVD -> ESTABLISHED).  NULL on connection
     * sockets. */
    tcp_accept_fn accept;        /**< Child-established callback.          */
    tcp_recv_fn recv;            /**< Receive callback.                    */

    /* Retransmit timer.  A single timer per socket tracks the
     * earliest unacked segment deadline.  When it fires, tcp_tmr
     * retransmits every segment whose deadline has expired and
     * re-arms the timer to the next earliest deadline. */
    bool rtx_active;
    eas_tick_t rtx_deadline;

    struct tcp_sock *parent;     /**< Listener this child was forked from
                                      (NULL once established / detached). */

    /* Send / receive sequence numbers (host byte order).  Filled in
     * during the handshake; meaningful once state >= SYN_RCVD. */
    uint32_t snd_una;            /**< Oldest unacknowledged byte.          */
    uint32_t snd_nxt;            /**< Next byte to send.                   */
    uint32_t rcv_nxt;            /**< Next byte expected from peer.        */

    struct dlist unsent;         /**< Segments queued for sending.         */
    struct dlist unacked;        /**< Segments sent but not yet acked.     */
};

/**
 * @brief Initialize the TCP subsystem.
 */
void tcp_init(void);

/**
 * @brief Allocate a new TCP socket.
 *
 * @return Pointer on success, NULL on failure.
 */
struct tcp_sock *tcp_new(void);

/**
 * @brief Free a TCP socket (removes it from the global list).
 */
void tcp_remove(struct tcp_sock *sock);

/**
 * @brief Bind a socket to a local IP and port.
 *
 * @param sock  socket to bind.
 * @param ip   Local IP (0 = any).
 * @param port Local port (host byte order, 0 = auto-assign ephemeral).
 * @return NET_ERR_OK or NET_ERR_USE if port is taken.
 */
net_err_t tcp_bind(struct tcp_sock *sock, uint32_t ip, uint16_t port);

/**
 * @brief Bind a socket to a local IP and port and place it in LISTEN.
 *
 * Equivalent to @c tcp_bind followed by a transition to the LISTEN
 * state, after which incoming SYNs for the local port trigger the
 * passive-open handshake.
 *
 * @param sock  socket to bind.
 * @param ip   Local IP (0 = any).
 * @param port Local port (host byte order).
 * @return NET_ERR_OK or NET_ERR_USE if port is taken.
 */
net_err_t tcp_listen(struct tcp_sock *sock, uint32_t ip, uint16_t port);

/**
 * @brief Register the accept callback on a listening socket.
 *
 * The callback runs when a child forked by @p sock completes its
 * passive handshake.  The child is detached from @p listener before
 * the call (it stops counting against the listen backlog,
 * CONFIG_NET_TCP_BACKLOG, and outlives the listener).  Children are
 * handed over in net-thread context, i.e. from the same thread that
 * drives the recv callbacks.
 *
 * @param sock   Listening socket.
 * @param accept Callback, or NULL to unregister.
 * @param arg    Opaque argument passed to the callback.
 */
void tcp_accept(struct tcp_sock *sock, tcp_accept_fn accept, void *arg);

/**
 * @brief Connect a socket to a remote IP and port.
 *
 * @param sock  socket to connect.
 * @param ip   Remote IP (network byte order).
 * @param port Remote port (host byte order).
 * @return NET_ERR_OK on success.
 */
net_err_t tcp_connect(struct tcp_sock *sock, uint32_t ip, uint16_t port);

/**
 * @brief Disconnect a socket (clears the remote endpoint).
 */
void tcp_disconnect(struct tcp_sock *sock);

/**
 * @brief Set the receive callback.
 */
void tcp_recv(struct tcp_sock *sock, tcp_recv_fn recv, void *arg);

#ifdef __cplusplus
}
#endif

#endif /* NET_TCP_H */
