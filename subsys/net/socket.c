/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief BSD-style socket API over the raw TCP/UDP layers
 *
 * Bridges the callback-based raw API (net-thread context) to
 * blocking application threads.  Each socket slot owns a semaphore:
 * raw-API callbacks enqueue what arrived and give it, blocked calls
 * take it.  All slot state is owned under the core net lock, which
 * this layer takes and releases internally -- callbacks already run
 * with it held.
 *
 * Raw-callback ownership rules: the accept callback adopts the
 * forked child into its own slot (re-registering its recv with the
 * new slot as argument, replacing the inherited listener slot);
 * received segments the queue cannot take are dropped, which TCP
 * recovers from by retransmission.
 */

#include <errno.h>
#include <stdint.h>
#include <string.h>

#include <eas/config.h>
#include <eas/dlist.h>
#include <eas/net/net.h>
#include <eas/net/nbuf.h>
#include <eas/net/socket.h>
#include <eas/net/tcp.h>
#include <eas/net/udp.h>
#include <eas/semaphore.h>
#include <eas/thread.h>

#include "memp.h"

/** Maximum number of open sockets. */
#define SOCKET_MAX CONFIG_NET_SOCKET_MAX

/** Receive/accept queue depth per socket. */
#define SOCKET_RXQ CONFIG_NET_SOCKET_RXQ

/** close(): poll ticks while the FIN handshake drains. */
#define SOCKET_CLOSE_POLL_MS 20u
#define SOCKET_CLOSE_POLLS   ((CONFIG_TCP_TIME_WAIT_MS / SOCKET_CLOSE_POLL_MS) + 50u)

/** send(): memory-pressure retry loop bound. */
#define SOCKET_SEND_POLLS 200u

/** One queued TCP segment (offset = bytes already copied out). */
struct sock_rx_ent {
	struct dlist_node node;
	struct nbuf *nb;
	uint16_t offset;
	uint32_t src_ip;   /**< UDP only: sender, network byte order. */
	uint16_t src_port; /**< UDP only: sender, host byte order.    */
};

/** One connection queued on a listener, waiting for accept(). */
struct sock_acc_ent {
	struct dlist_node node;
	struct tcp_sock *tcp;
};

struct sock_slot {
	bool used;
	uint8_t type; /**< SOCK_STREAM or SOCK_DGRAM.            */
	union {
		struct tcp_sock *tcp;
		struct udp_sock *udp;
	};
	struct eas_sem sem;   /**< Wake-up for blocked calls.       */
	struct dlist rxq;     /**< Queued sock_rx_ent.              */
	struct dlist acceptq; /**< Queued sock_acc_ent (listeners). */
};

static struct sock_slot sockets[SOCKET_MAX];
static bool sockets_ready;

MEMPOOL_DECLARE(sock_rx_pool, SOCKET_RXQ, sizeof(struct sock_rx_ent));
MEMPOOL_DECLARE(sock_acc_pool, SOCKET_MAX, sizeof(struct sock_acc_ent));

/* ---- Slot helpers (callers hold the net lock) --------------------------- */

/* slot_drain() and slot_release() are mutually recursive (closing a
 * listener drains its queued children, releasing their slots). */
static struct sock_slot *slot_by_tcp(const struct tcp_sock *tcp);
static void slot_release(struct sock_slot *slot);

static struct sock_slot *slot_get(int s)
{
	if (s < 0 || s >= SOCKET_MAX || !sockets[s].used)
		return NULL;
	return &sockets[s];
}

static struct sock_slot *slot_alloc(uint8_t type)
{
	struct sock_slot *slot;

	for (int i = 0; i < SOCKET_MAX; i++) {
		slot = &sockets[i];
		if (slot->used)
			continue;
		slot->used = true;
		slot->type = type;
		dlist_init(&slot->rxq);
		dlist_init(&slot->acceptq);
		eas_sem_init(&slot->sem, 0, 0x7FFFu);
		return slot;
	}
	return NULL;
}

static void slot_drain(struct sock_slot *slot)
{
	struct dlist_node *node;

	while ((node = dlist_remove_head(&slot->rxq)) != NULL) {
		struct sock_rx_ent *ent = (struct sock_rx_ent *)node;

		nbuf_free(ent->nb);
		memp_free(MEMPOOL_DESC(sock_rx_pool), ent);
	}
	while ((node = dlist_remove_head(&slot->acceptq)) != NULL) {
		struct sock_acc_ent *ent = (struct sock_acc_ent *)node;
		struct sock_slot *cslot = slot_by_tcp(ent->tcp);

		tcp_remove(ent->tcp);
		/* Children were adopted into their own slots at handshake
		 * time; a never-accepted one would leak its slot here. */
		if (cslot != NULL && cslot != slot)
			slot_release(cslot);
		memp_free(MEMPOOL_DESC(sock_acc_pool), ent);
	}
}

static void slot_release(struct sock_slot *slot)
{
	slot_drain(slot);
	/* Wake anyone blocked on this socket so they re-validate the
	 * descriptor (and fail with -EBADF) instead of sleeping on. */
	eas_sem_give_all(&slot->sem);
	slot->used = false;
}

static struct sock_slot *slot_by_tcp(const struct tcp_sock *tcp)
{
	for (int i = 0; i < SOCKET_MAX; i++) {
		if (sockets[i].used && sockets[i].type == SOCK_STREAM && sockets[i].tcp == tcp)
			return &sockets[i];
	}
	return NULL;
}

/* POSIX implicit bind: the raw stack refuses connect/sendto on an
 * unbound socket, so give it an ephemeral port first (callers hold
 * the net lock; bind takes it recursively).  A no-op when the
 * application bound explicitly -- bind() never leaves local_port 0. */
static net_err_t sock_ensure_bound(struct sock_slot *slot)
{
	if (slot->type == SOCK_STREAM) {
		if (slot->tcp->local_port == 0)
			return tcp_bind(slot->tcp, 0, 0);
	} else if (slot->udp->local_port == 0) {
		return udp_bind(slot->udp, 0, 0);
	}
	return NET_ERR_OK;
}

/* ---- sockaddr helpers ---------------------------------------------------- */

static int sock_addr_get(const struct sockaddr *addr, socklen_t addrlen, uint32_t *ip,
			 uint16_t *port)
{
	const struct sockaddr_in *in = (const struct sockaddr_in *)addr;

	if (addr == NULL || addrlen < sizeof(*in) || in->sin_family != AF_INET)
		return -EINVAL;

	*ip = in->sin_addr.s_addr;       /* network byte order. */
	*port = net_ntohs(in->sin_port); /* stack wants host order. */
	return 0;
}

static void sock_addr_put(struct sockaddr *addr, socklen_t *addrlen, uint32_t ip, uint16_t port)
{
	struct sockaddr_in *in = (struct sockaddr_in *)addr;

	if (addr == NULL || addrlen == NULL || *addrlen < sizeof(*in))
		return;

	in->sin_family = AF_INET;
	in->sin_port = net_htons(port);
	in->sin_addr.s_addr = ip;
	memset(in->sin_zero, 0, sizeof(in->sin_zero));
	*addrlen = sizeof(*in);
}

/* ---- Raw-API callbacks (net thread, net lock held) ----------------------- */

static void sock_tcp_recv_cb(void *arg, struct tcp_sock *tcp, struct nbuf *nb, uint32_t src_ip,
			     uint16_t src_port)
{
	struct sock_rx_ent *ent;
	struct sock_slot *slot = arg;

	(void)src_ip;
	(void)src_port;

	/* A forked child inherits the listener's recv/arg; by the time
	 * it carries payload it has been adopted (see sock_tcp_accept_cb),
	 * so a mismatch means an abandoned pcb -- drop safely. */
	if (slot->tcp != tcp) {
		slot = slot_by_tcp(tcp);
		if (slot == NULL) {
			nbuf_free(nb);
			return;
		}
	}

	ent = memp_alloc(MEMPOOL_DESC(sock_rx_pool));
	if (ent == NULL) {
		nbuf_free(nb); /* full queue: TCP recovers by retransmission. */
		return;
	}
	ent->nb = nb;
	ent->offset = 0;
	dlist_append(&slot->rxq, &ent->node);
	eas_sem_give(&slot->sem);
}

static void sock_tcp_accept_cb(void *arg, struct tcp_sock *listener, struct tcp_sock *newsock)
{
	struct sock_acc_ent *ent;
	struct sock_slot *lslot = arg;
	struct sock_slot *slot;

	(void)listener;

	slot = slot_alloc(SOCK_STREAM);
	if (slot == NULL)
		goto drop;
	slot->tcp = newsock;
	/* Re-register: children fork with the listener's recv/arg. */
	tcp_recv(newsock, sock_tcp_recv_cb, slot);

	ent = memp_alloc(MEMPOOL_DESC(sock_acc_pool));
	if (ent == NULL)
		goto drop;
	ent->tcp = newsock;
	dlist_append(&lslot->acceptq, &ent->node);
	eas_sem_give(&lslot->sem);
	return;

drop:
	tcp_remove(newsock);
}

static void sock_udp_recv_cb(void *arg, struct udp_sock *udp, struct nbuf *nb, uint32_t src_ip,
			     uint16_t src_port)
{
	struct sock_rx_ent *ent;
	struct sock_slot *slot = arg;

	(void)udp;

	ent = memp_alloc(MEMPOOL_DESC(sock_rx_pool));
	if (ent == NULL) {
		nbuf_free(nb); /* full queue: datagram dropped. */
		return;
	}
	ent->nb = nb;
	ent->offset = 0;
	ent->src_ip = src_ip;
	ent->src_port = src_port;
	dlist_append(&slot->rxq, &ent->node);
	eas_sem_give(&slot->sem);
}

/* ---- Lifecycle ------------------------------------------------------------ */

int socket(int domain, int type, int protocol)
{
	struct sock_slot *slot;

	(void)protocol;

	if (domain != AF_INET)
		return -EAFNOSUPPORT;
	if (type != SOCK_STREAM && type != SOCK_DGRAM)
		return -EPROTOTYPE;

	net_lock();
	/* Lazy init (net_init() does not know this layer exists). */
	if (!sockets_ready) {
		memp_init(MEMPOOL_DESC(sock_rx_pool));
		memp_init(MEMPOOL_DESC(sock_acc_pool));
		sockets_ready = true;
	}
	slot = slot_alloc((uint8_t)type);
	if (slot == NULL) {
		net_unlock();
		return -ENOMEM;
	}
	if (type == SOCK_STREAM) {
		slot->tcp = tcp_new();
		if (slot->tcp == NULL) {
			slot_release(slot);
			net_unlock();
			return -ENOMEM;
		}
		/* Raw-API contract: a socket delivers nothing until its
		 * recv handler is registered -- do it up front so client
		 * sockets receive after connect() (listeners re-register
		 * the same handler in listen(); accepted children are
		 * re-registered to their own slot on adoption). */
		tcp_recv(slot->tcp, sock_tcp_recv_cb, slot);
	} else {
		slot->udp = udp_new();
		if (slot->udp == NULL) {
			slot_release(slot);
			net_unlock();
			return -ENOMEM;
		}
		udp_recv(slot->udp, sock_udp_recv_cb, slot);
	}
	net_unlock();

	return (int)(slot - sockets);
}

int bind(int s, const struct sockaddr *addr, socklen_t addrlen)
{
	struct sock_slot *slot;
	uint32_t ip;
	uint16_t port;
	net_err_t err;

	if (sock_addr_get(addr, addrlen, &ip, &port) < 0)
		return -EINVAL;

	net_lock();
	slot = slot_get(s);
	if (slot == NULL) {
		net_unlock();
		return -EBADF;
	}
	if (slot->type == SOCK_STREAM)
		err = tcp_bind(slot->tcp, ip, port);
	else
		err = udp_bind(slot->udp, ip, port);
	net_unlock();

	return net_err_to_errno(err);
}

int listen(int s, int backlog)
{
	struct sock_slot *slot;
	net_err_t err;

	(void)backlog; /* the stack's CONFIG_TCP_BACKLOG governs. */

	net_lock();
	slot = slot_get(s);
	if (slot == NULL || slot->type != SOCK_STREAM) {
		net_unlock();
		return -EBADF;
	}
	err = tcp_listen(slot->tcp, 0, 0);
	if (err == NET_ERR_OK) {
		tcp_accept(slot->tcp, sock_tcp_accept_cb, slot);
		/* Children fork with the listener's recv/arg; each child
		 * is re-registered to its own slot on adoption. */
		tcp_recv(slot->tcp, sock_tcp_recv_cb, slot);
	}
	net_unlock();

	return net_err_to_errno(err);
}

int accept(int s, struct sockaddr *addr, socklen_t *addrlen)
{
	struct sock_acc_ent *ent;
	struct sock_slot *slot;
	struct tcp_sock *tcp;

	net_lock();
	slot = slot_get(s);
	if (slot == NULL || slot->type != SOCK_STREAM) {
		net_unlock();
		return -EBADF;
	}

	for (;;) {
		ent = (struct sock_acc_ent *)dlist_remove_head(&slot->acceptq);
		if (ent != NULL)
			break;
		net_unlock();
		eas_sem_take(&slot->sem, EAS_SEM_WAIT_FOREVER);
		net_lock();
		slot = slot_get(s);
		if (slot == NULL) {
			net_unlock();
			return -EBADF;
		}
	}

	tcp = ent->tcp;
	{
		/* Peer address, descriptor and the queue entry are all
		 * handled under the lock: after the unlock another
		 * thread may close the listener, whose drain releases
		 * the child's slot too -- slot_by_tcp() must not be
		 * called on an unlocked view. */
		uint32_t rip = tcp->remote_ip;
		uint16_t rport = tcp->remote_port;
		struct sock_slot *cslot = slot_by_tcp(tcp);
		int fd;

		memp_free(MEMPOOL_DESC(sock_acc_pool), ent);
		net_unlock();

		if (cslot == NULL)
			return -EBADF; /* released concurrently */
		fd = (int)(cslot - sockets);

		sock_addr_put(addr, addrlen, rip, rport);
		return fd;
	}
}

int connect(int s, const struct sockaddr *addr, socklen_t addrlen)
{
	struct sock_slot *slot;
	uint32_t ip;
	uint16_t port;
	net_err_t err;

	if (sock_addr_get(addr, addrlen, &ip, &port) < 0)
		return -EINVAL;

	net_lock();
	slot = slot_get(s);
	if (slot == NULL) {
		net_unlock();
		return -EBADF;
	}
	err = sock_ensure_bound(slot);
	if (err != NET_ERR_OK) {
		net_unlock();
		return net_err_to_errno(err);
	}
	if (slot->type == SOCK_STREAM) {
		err = tcp_connect(slot->tcp, ip, port);
		net_unlock();
		if (err != NET_ERR_OK)
			return net_err_to_errno(err);

		/* The handshake completes in the net thread; the stack
		 * aborts to CLOSED when its SYN retries run out. */
		for (;;) {
			net_lock();
			{
				uint8_t state = slot->tcp->state;

				net_unlock();
				if (state == TCP_ESTABLISHED)
					return 0;
				if (state == TCP_CLOSED)
					return -ECONNREFUSED;
			}
			eas_thread_sleep(SOCKET_CLOSE_POLL_MS);
		}
	}

	err = udp_connect(slot->udp, ip, port);
	net_unlock();
	return net_err_to_errno(err);
}

/* ---- Send ------------------------------------------------------------------ */

/* Stream send with memory-pressure retries.  The descriptor is
 * re-validated on every attempt and the core lock is released around
 * the wait: sleeping with the net lock held would stall the net
 * thread -- exactly the thread that has to drain the queues and free
 * the buffers we are waiting for.  A concurrent close surfaces as
 * -EBADF, matching recvfrom's re-validation idiom. */
static int sock_stream_send(int s, const void *buf, size_t len)
{
	unsigned int tries;

	if (len > 0xFFFFu)
		len = 0xFFFFu;

	for (tries = 0;; tries++) {
		struct sock_slot *slot;
		net_err_t err;

		net_lock();
		slot = slot_get(s);
		if (slot == NULL || slot->type != SOCK_STREAM) {
			net_unlock();
			return -EBADF;
		}
		err = tcp_send(slot->tcp, buf, (uint16_t)len);
		net_unlock();

		if (err == NET_ERR_OK)
			return (int)len;
		if (err != NET_ERR_MEM && err != NET_ERR_BUF)
			return net_err_to_errno(err);
		if (tries >= SOCKET_SEND_POLLS)
			return -ENOMEM;
		eas_thread_sleep(SOCKET_CLOSE_POLL_MS);
	}
}

static int sock_dgram_sendto(int s, const void *buf, size_t len, const struct sockaddr *addr,
			     socklen_t addrlen)
{
	struct sock_slot *slot;
	struct nbuf *nb;
	uint32_t ip = 0;
	uint16_t port = 0;
	net_err_t err;

	if (len > 0xFFFFu)
		return -EMSGSIZE;

	net_lock();
	slot = slot_get(s);
	if (slot == NULL || slot->type != SOCK_DGRAM) {
		net_unlock();
		return slot == NULL ? -EBADF : -EISCONN;
	}

	if (addr != NULL) {
		if (sock_addr_get(addr, addrlen, &ip, &port) < 0) {
			net_unlock();
			return -EINVAL;
		}
	} else if (slot->udp->remote_ip != 0) {
		ip = slot->udp->remote_ip;
		port = slot->udp->remote_port;
	} else {
		net_unlock();
		return -EDESTADDRREQ;
	}

	/* Implicit bind first -- udp_sendto() refuses unbound sockets. */
	err = sock_ensure_bound(slot);
	if (err != NET_ERR_OK) {
		net_unlock();
		return net_err_to_errno(err);
	}

	nb = nbuf_alloc(NET_NBUF_HEADROOM, (uint16_t)len);
	if (nb == NULL) {
		net_unlock();
		return -ENOMEM;
	}
	/* nbuf_put() publishes the payload into nb->len (the raw-API
	 * idiom; a fresh nbuf has len 0 and only capacity). */
	memcpy(nbuf_put(nb, (uint16_t)len), buf, len);

	err = udp_sendto(slot->udp, nb, ip, port);
	net_unlock();
	if (err != NET_ERR_OK)
		nbuf_free(nb); /* still ours on failure. */
	return err == NET_ERR_OK ? (int)len : net_err_to_errno(err);
}

int send(int s, const void *buf, size_t len)
{
	struct sock_slot *slot;
	uint8_t type;

	/* Only pick the protocol branch under the lock: both send
	 * helpers re-validate the descriptor themselves and must run
	 * WITHOUT the core lock held (the stream path waits under
	 * memory pressure). */
	net_lock();
	slot = slot_get(s);
	if (slot == NULL) {
		net_unlock();
		return -EBADF;
	}
	type = slot->type;
	net_unlock();

	if (type == SOCK_STREAM)
		return sock_stream_send(s, buf, len);
	return sock_dgram_sendto(s, buf, len, NULL, 0);
}

int sendto(int s, const void *buf, size_t len, const struct sockaddr *addr, socklen_t addrlen)
{
	if (addr == NULL)
		return send(s, buf, len);

	return sock_dgram_sendto(s, buf, len, addr, addrlen);
}

/* ---- Receive ---------------------------------------------------------------- */

/* Copy out of the receive queue (caller holds the net lock).  Streams
 * concatenate queued segments; datagrams deliver one per call and drop
 * their tail. */
static int sock_rx_copy(struct sock_slot *slot, void *buf, size_t len, uint32_t *src_ip,
			uint16_t *src_port)
{
	struct dlist_node *node = dlist_peek_head(&slot->rxq);

	if (node == NULL)
		return 0;

	if (slot->type == SOCK_DGRAM) {
		struct sock_rx_ent *ent = (struct sock_rx_ent *)node;
		size_t n = len < ent->nb->len ? len : ent->nb->len;

		dlist_remove_head(&slot->rxq);
		memcpy(buf, nbuf_data(ent->nb, 0), n);
		if (src_ip != NULL)
			*src_ip = ent->src_ip;
		if (src_port != NULL)
			*src_port = ent->src_port;
		nbuf_free(ent->nb);
		memp_free(MEMPOOL_DESC(sock_rx_pool), ent);
		return (int)n;
	}

	/* Stream: fill from as many queued segments as @p len takes. */
	{
		size_t total = 0;

		while (len > 0 && (node = dlist_peek_head(&slot->rxq)) != NULL) {
			struct sock_rx_ent *ent = (struct sock_rx_ent *)node;
			uint16_t avail = ent->nb->len - ent->offset;
			size_t n = len < avail ? len : avail;

			memcpy((uint8_t *)buf + total, nbuf_data(ent->nb, ent->offset), n);
			ent->offset = (uint16_t)(ent->offset + n);
			total += n;
			len -= n;
			if (ent->offset == ent->nb->len) {
				dlist_remove(&ent->node);
				nbuf_free(ent->nb);
				memp_free(MEMPOOL_DESC(sock_rx_pool), ent);
			}
		}
		return (int)total;
	}
}

int recv(int s, void *buf, size_t len)
{
	return recvfrom(s, buf, len, NULL, NULL);
}

int recvfrom(int s, void *buf, size_t len, struct sockaddr *src_addr, socklen_t *addrlen)
{
	struct sock_slot *slot;
	uint32_t src_ip = 0;
	uint16_t src_port = 0;
	int ret;

	if (buf == NULL || len == 0)
		return -EINVAL;

	net_lock();
	slot = slot_get(s);
	if (slot == NULL) {
		net_unlock();
		return -EBADF;
	}

	for (;;) {
		ret = sock_rx_copy(slot, buf, len, &src_ip, &src_port);
		if (ret > 0)
			break;

		if (slot->type == SOCK_STREAM) {
			uint8_t state = slot->tcp->state;

			/* Peer's FIN shows as CLOSE_WAIT and later; a
			 * drained queue there is the end of the stream.
			 * CLOSED without our own close means the
			 * connection died (RST / refused). */
			if (state == TCP_CLOSED) {
				ret = -ECONNRESET;
				break;
			}
			if (state >= TCP_CLOSE_WAIT) {
				ret = 0;
				break;
			}
		}

		net_unlock();
		eas_sem_take(&slot->sem, EAS_SEM_WAIT_FOREVER);
		net_lock();
		slot = slot_get(s);
		if (slot == NULL) {
			net_unlock();
			return -EBADF;
		}
	}
	net_unlock();

	sock_addr_put(src_addr, addrlen, src_ip, src_port);
	return ret;
}

/* ---- Close ------------------------------------------------------------------- */

int closesocket(int s)
{
	struct sock_slot *slot;
	net_err_t err = NET_ERR_OK;

	net_lock();
	slot = slot_get(s);
	if (slot == NULL) {
		net_unlock();
		return -EBADF;
	}

	if (slot->type == SOCK_STREAM) {
		struct tcp_sock *tcp = slot->tcp;

		err = tcp_close(tcp);
		if (err == NET_ERR_OK) {
			/* Graceful close: wait for the FIN handshake to
			 * land in CLOSED (TIME_WAIT dwell included) so
			 * the pcb is safe to release. */
			unsigned int polls = SOCKET_CLOSE_POLLS;

			while (tcp->state != TCP_CLOSED && polls-- > 0) {
				net_unlock();
				eas_thread_sleep(SOCKET_CLOSE_POLL_MS);
				net_lock();
			}
		}
		tcp_remove(tcp);
	} else {
		udp_remove(slot->udp);
	}

	slot_release(slot);
	net_unlock();

	return net_err_to_errno(err);
}
