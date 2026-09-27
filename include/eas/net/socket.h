/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief BSD-style socket API over the raw TCP/UDP layers
 *
 * A small sequential (blocking) socket interface in the POSIX shape:
 * calls return 0 / a byte count on success and a negative errno on
 * failure -- the mapping the stack's internal net_err_t values are
 * meant to feed at this boundary (see eas/net/err.h).
 *
 * The layer bridges the callback-based raw API (which runs in net
 * thread context) to blocking application threads: each socket owns
 * a semaphore the raw-API callbacks give, and blocked calls take.
 * Application threads must not hold the core net lock across these
 * calls -- the layer serializes with it internally.
 *
 * Supported today: AF_INET, SOCK_STREAM (TCP) and SOCK_DGRAM (UDP).
 * Datagram sockets deliver one datagram per recvfrom(); excess bytes
 * are dropped.  closesocket() performs a graceful TCP close and may
 * block briefly while the FIN handshake drains (bounded by the
 * TIME_WAIT dwell); datagram sockets close immediately.
 *
 * Streams need the peer to behave: send() only accepts bytes into
 * the stack (window and peer permitting) and recv() returns 0 once
 * the peer closed, so a connection reset surfaces as -ECONNRESET.
 */

#ifndef NET_SOCKET_H
#define NET_SOCKET_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Address family: IPv4 (the only one the stack speaks). */
#define AF_INET 1

/** Socket type: sequenced, reliable, connection-based byte stream. */
#define SOCK_STREAM 1

/** Socket type: connectionless, fixed-maximum-length datagrams. */
#define SOCK_DGRAM 2

typedef uint32_t socklen_t;

/** Generic address; cast to struct sockaddr_in for AF_INET. */
struct sockaddr {
	uint16_t sa_family;
};

struct in_addr {
	uint32_t s_addr; /**< IPv4 address, network byte order. */
};

/** IPv4 socket address (ports and addresses in network byte order). */
struct sockaddr_in {
	uint16_t sin_family;     /**< AF_INET.                    */
	uint16_t sin_port;       /**< Port, network byte order.   */
	struct in_addr sin_addr; /**< Address, network byte order. */
	uint8_t sin_zero[8];     /**< Unused; must be zero.       */
};

/**
 * @brief Create a socket.
 *
 * @param domain   AF_INET.
 * @param type     SOCK_STREAM (TCP) or SOCK_DGRAM (UDP).
 * @param protocol 0 (implied by type).
 * @return Socket descriptor (>= 0) or negative errno.
 */
int socket(int domain, int type, int protocol);

/**
 * @brief Bind a socket to a local address and port.
 *
 * Port 0 binds an ephemeral port.  @p addrlen is not interpreted
 * (AF_INET/sizeof(struct sockaddr_in) is implied).
 *
 * @return 0 or negative errno (-EADDRINUSE when taken).
 */
int bind(int s, const struct sockaddr *addr, socklen_t addrlen);

/**
 * @brief Mark a stream socket as accepting connections.
 *
 * The depth of the pending-connection queue is the stack's
 * CONFIG_TCP_BACKLOG, not @p backlog.
 *
 * @return 0 or negative errno.
 */
int listen(int s, int backlog);

/**
 * @brief Accept a connection on a listening socket.
 *
 * Blocks until a connection completes its handshake.  @p addr, when
 * non-NULL, receives the peer's address.
 *
 * @return A new socket descriptor, or negative errno.
 */
int accept(int s, struct sockaddr *addr, socklen_t *addrlen);

/**
 * @brief Connect a socket to a remote address.
 *
 * Streams: performs the TCP handshake, blocking until it completes
 * (or -ECONNREFUSED once the stack exhausts its SYN retries).
 * Datagrams: fixes the default peer for send()/recv().
 *
 * @return 0 or negative errno.
 */
int connect(int s, const struct sockaddr *addr, socklen_t addrlen);

/**
 * @brief Send data on a connected socket.
 *
 * Streams: queues @p len bytes into the stack; under memory pressure
 * it retries briefly, then returns -ENOMEM with nothing queued.
 * Datagram sockets must have been connected.
 *
 * @return Number of bytes accepted, or negative errno.
 */
int send(int s, const void *buf, size_t len);

/**
 * @brief Send a datagram to the given address.
 *
 * @return Number of bytes accepted, or negative errno.
 */
int sendto(int s, const void *buf, size_t len, const struct sockaddr *addr, socklen_t addrlen);

/**
 * @brief Receive data on a connected socket.
 *
 * Streams: copies queued received bytes, blocking when none are
 * available; returns 0 after the peer performed an orderly close.
 * Datagram sockets must have been connected.
 *
 * @return Number of bytes copied, 0 on orderly close, negative errno.
 */
int recv(int s, void *buf, size_t len);

/**
 * @brief Receive a datagram, reporting its source.
 *
 * Copies at most @p len bytes of the oldest queued datagram and
 * drops the rest of it.  @p src_addr, when non-NULL, receives the
 * sender's address.
 *
 * @return Number of bytes copied, or negative errno.
 */
int recvfrom(int s, void *buf, size_t len, struct sockaddr *src_addr, socklen_t *addrlen);

/**
 * @brief Close a socket and release its descriptor.
 *
 * Streams: performs the graceful close handshake; may block while
 * the connection drains (bounded by the stack's TIME_WAIT dwell).
 * Datagrams: immediate.
 *
 * @return 0 or negative errno.
 */
int closesocket(int s);

#ifdef __cplusplus
}
#endif

#endif /* NET_SOCKET_H */
