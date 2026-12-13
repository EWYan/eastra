/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file
 * @brief VFS-level I/O multiplexing (poll / select) and provider interface
 *
 * Implements POSIX-style poll() and select() in subsys/fs, independent of
 * any particular subsystem.  Subsystems that expose descriptors (sockets,
 * serial devices, pipes, ...) register an @c eas_poll_ops handler for
 * their descriptor range via @c eas_poll_register() and wake blocked
 * waiters via @c eas_poll_notify().
 */

#ifndef EAS_POLL_H
#define EAS_POLL_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef uint32_t nfds_t;

/** Time specification shared by select() and socket timeout options. */
struct timeval {
	long tv_sec;  /**< Whole seconds.        */
	long tv_usec; /**< Microseconds [0, 1e6). */
};

/* Standard poll event bits (our own ABI values, matching POSIX numbering). */
#ifndef POLLIN
#define POLLIN 0x001
#endif
#ifndef POLLOUT
#define POLLOUT 0x004
#endif
#ifndef POLLERR
#define POLLERR 0x008
#endif
#ifndef POLLHUP
#define POLLHUP 0x010
#endif
#ifndef POLLNVAL
#define POLLNVAL 0x020
#endif

/** One descriptor watched by poll(). */
struct pollfd {
	int fd;        /**< Descriptor to watch.                        */
	short events;  /**< Requested POLLIN / POLLOUT.                 */
	short revents; /**< Returned: occurred events, or POLLNVAL.     */
};

/** Descriptor-set size for select(). */
#define FD_SETSIZE 32

/** A bitset of descriptors for select(). */
typedef struct {
	uint32_t bits[FD_SETSIZE / 32];
} fd_set;

#define FD_SET(n, p)                                             \
	do {                                                     \
		if ((n) >= 0 && (n) < FD_SETSIZE)                \
			(p)->bits[(n) / 32] |= 1u << ((n) % 32); \
	} while (0)

#define FD_CLR(n, p)                                                \
	do {                                                        \
		if ((n) >= 0 && (n) < FD_SETSIZE)                   \
			(p)->bits[(n) / 32] &= ~(1u << ((n) % 32)); \
	} while (0)

#define FD_ISSET(n, p) \
	((n) >= 0 && (n) < FD_SETSIZE ? (int)(((p)->bits[(n) / 32] >> ((n) % 32)) & 1u) : 0)

#define FD_ZERO(p)                                                    \
	do {                                                          \
		for (unsigned int _i = 0; _i < FD_SETSIZE / 32; _i++) \
			(p)->bits[_i] = 0;                            \
	} while (0)

/**
 * @brief Provider callbacks for a registered descriptor range.
 */
struct eas_poll_ops {
	/**
	 * Query current readiness of @p fd for requested @p events.
	 * Called from thread context during poll(); the provider is
	 * responsible for its own locking.  Must return POLLNVAL when
	 * @p fd is not currently open.
	 */
	short (*poll_events)(void *ctx, int fd, short events);
};

/**
 * @brief Register a poll provider covering descriptor range [base, base + count).
 *
 * Idempotent if the exact same (base, count, ops, ctx) is already registered.
 *
 * @return 0 on success, -EINVAL on bad arguments, -EEXIST on overlapping range,
 *         -ENOMEM if the provider table is full.
 */
int eas_poll_register(int base, int count, const struct eas_poll_ops *ops, void *ctx);

/**
 * @brief Wake blocked poll() / select() waiters watching descriptor @p fd.
 *
 * Safe to call from both thread and ISR context.  Pass @p fd < 0 to wake
 * all blocked waiters unconditionally.
 */
void eas_poll_notify(int fd);

/**
 * @brief Wait for readiness on a set of descriptors.
 *
 * @param fds      Array of pollfd entries; @p revents is filled in.
 * @param nfds     Number of entries.
 * @param timeout  -1 block until ready, 0 scan once, else milliseconds to wait.
 *
 * @return Number of entries with non-zero @p revents, 0 on timeout, or
 *         negative errno.
 */
int poll(struct pollfd *fds, nfds_t nfds, int timeout);

/**
 * @brief Wait for readiness (poll() in fd_set clothing).
 *
 * readfds maps to POLLIN, writefds to POLLOUT and exceptfds to
 * POLLERR / POLLHUP / POLLNVAL.  Descriptors in [0, min(nfds, FD_SETSIZE))
 * are checked.  @p timeout is not modified on return.
 *
 * @return Number of ready descriptors, 0 on timeout, or negative errno.
 */
int select(int nfds, fd_set *readfds, fd_set *writefds, fd_set *exceptfds, struct timeval *timeout);

#ifdef __cplusplus
}
#endif

#endif /* EAS_POLL_H */
