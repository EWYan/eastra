/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file
 * @brief VFS-level event-driven poll() and select() implementation
 *
 * Subsystems (sockets, serial devices, pipes, ...) register a descriptor
 * range with @c eas_poll_register() and signal state changes via
 * @c eas_poll_notify().
 *
 * Lost-wakeup freedom without coupling to any provider's internal lock:
 * poll() links its stack-local waiter onto @c poll_waiters BEFORE
 * querying providers.  Any notification arriving after a provider scan
 * observes "not ready" raises the waiter's binary semaphore to 1, so the
 * subsequent eas_sem_take() returns immediately and rescans.
 *
 * Lifetime safety: @c eas_poll_notify() runs under eas_sched_lock() in
 * thread context (or in ISR context, where threads cannot preempt), so
 * no poll() caller can return and unwind its stack-local waiter while
 * notifications are in flight.  List link/unlink uses eas_enter_critical()
 * so ISRs always observe a consistent waiter list.
 */

#include <errno.h>
#include <limits.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <eas/arch.h>
#include <eas/clock.h>
#include <eas/dlist.h>
#include <eas/kernel.h>
#include <eas/poll.h>
#include <eas/sched.h>
#include <eas/semaphore.h>

#define EAS_POLL_MAX_PROVIDERS 8u

struct poll_provider {
	bool used;
	int base;
	int count;
	const struct eas_poll_ops *ops;
	void *ctx;
};

struct poll_waiter {
	struct dlist_node node;
	struct eas_sem sem;
	uint32_t fd_mask; /**< Watched fds in [0, 32).              */
	bool watch_high;  /**< True if any watched fd is >= 32.     */
};

static struct poll_provider poll_providers[EAS_POLL_MAX_PROVIDERS];
static struct dlist poll_waiters = DLIST_INIT(poll_waiters);

int eas_poll_register(int base, int count, const struct eas_poll_ops *ops, void *ctx)
{
	if (base < 0 || count <= 0 || count > INT_MAX - base || ops == NULL ||
	    ops->poll_events == NULL)
		return -EINVAL;

	unsigned int key = eas_enter_critical();
	int free_slot = -1;

	for (unsigned int i = 0; i < EAS_POLL_MAX_PROVIDERS; i++) {
		struct poll_provider *p = &poll_providers[i];

		if (!p->used) {
			if (free_slot < 0)
				free_slot = (int)i;
			continue;
		}
		if (p->base == base && p->count == count && p->ops == ops && p->ctx == ctx) {
			eas_exit_critical(key);
			return 0; /* already registered */
		}
		if (base < p->base + p->count && p->base < base + count) {
			eas_exit_critical(key);
			return -EEXIST;
		}
	}

	if (free_slot < 0) {
		eas_exit_critical(key);
		return -ENOMEM;
	}

	struct poll_provider *slot = &poll_providers[free_slot];

	slot->used = true;
	slot->base = base;
	slot->count = count;
	slot->ops = ops;
	slot->ctx = ctx;
	eas_exit_critical(key);
	return 0;
}

static short poll_query_fd(int fd, short events)
{
	if (fd < 0)
		return POLLNVAL;

	const struct eas_poll_ops *ops = NULL;
	void *ctx = NULL;
	unsigned int key = eas_enter_critical();

	for (unsigned int i = 0; i < EAS_POLL_MAX_PROVIDERS; i++) {
		struct poll_provider *p = &poll_providers[i];

		if (p->used && fd >= p->base && fd < p->base + p->count) {
			ops = p->ops;
			ctx = p->ctx;
			break;
		}
	}
	eas_exit_critical(key);

	if (ops == NULL)
		return POLLNVAL;
	return ops->poll_events(ctx, fd, events);
}

static bool waiter_matches(const struct poll_waiter *w, int fd)
{
	if (fd < 0)
		return true;
	if (fd < 32)
		return (w->fd_mask & (1u << (unsigned int)fd)) != 0u;
	return w->watch_high;
}

void eas_poll_notify(int fd)
{
	bool in_isr = arch_in_isr();

	if (!in_isr)
		eas_sched_lock();

	struct poll_waiter *w;

	dlist_for_each_entry(&poll_waiters, w, struct poll_waiter, node) {
		if (waiter_matches(w, fd))
			(void)eas_sem_give(&w->sem);
	}

	if (!in_isr)
		eas_sched_unlock();
}

static int poll_scan(struct pollfd *fds, nfds_t nfds)
{
	int nready = 0;

	for (nfds_t i = 0; i < nfds; i++) {
		fds[i].revents = poll_query_fd(fds[i].fd, fds[i].events);
		if (fds[i].revents != 0)
			nready++;
	}
	return nready;
}

int poll(struct pollfd *fds, nfds_t nfds, int timeout)
{
	if (arch_in_isr() || fds == NULL || nfds == 0)
		return -EINVAL;

	/* Fast path: non-blocking scan needs no waiter registration. */
	if (timeout == 0)
		return poll_scan(fds, nfds);

	eas_tick_t deadline = 0;
	bool bounded = (timeout > 0);

	if (bounded)
		deadline = eas_tick_get() + EAS_MS_TO_TICKS((uint32_t)timeout);

	struct poll_waiter waiter;

	dlist_node_init(&waiter.node);
	eas_sem_init(&waiter.sem, 0, 1u);
	waiter.fd_mask = 0;
	waiter.watch_high = false;
	for (nfds_t i = 0; i < nfds; i++) {
		if (fds[i].fd >= 0 && fds[i].fd < 32)
			waiter.fd_mask |= 1u << (unsigned int)fds[i].fd;
		else if (fds[i].fd >= 32)
			waiter.watch_high = true;
	}

	/* Link before scanning so any notification racing the scan sets
	 * waiter.sem to 1 and prevents a lost wakeup. */
	unsigned int key = eas_enter_critical();
	dlist_append(&poll_waiters, &waiter.node);
	eas_exit_critical(key);

	int ret = 0;

	for (;;) {
		int nready = poll_scan(fds, nfds);

		if (nready != 0) {
			ret = nready;
			break;
		}

		eas_tick_t wait = EAS_SEM_WAIT_FOREVER;

		if (bounded) {
			eas_tick_t now = eas_tick_get();

			if (CLOCK_EXPIRED(deadline, now)) {
				ret = 0;
				break;
			}
			wait = deadline - now;
		}

		int rc = eas_sem_take(&waiter.sem, wait);

		if (rc != 0 && rc != -ETIMEDOUT) {
			ret = rc;
			break;
		}
	}

	key = eas_enter_critical();
	if (dlist_node_in_list(&waiter.node))
		dlist_remove(&waiter.node);
	eas_exit_critical(key);
	return ret;
}

static int poll_timeval_ms(const struct timeval *tv)
{
	uint64_t ms = (uint64_t)tv->tv_sec * 1000u + ((uint64_t)tv->tv_usec + 999u) / 1000u;

	return (ms > (uint64_t)INT_MAX) ? INT_MAX : (int)ms;
}

int select(int nfds, fd_set *readfds, fd_set *writefds, fd_set *exceptfds, struct timeval *timeout)
{
	struct pollfd fds[FD_SETSIZE];
	nfds_t n = 0;
	int to_ms = -1;
	int ret;

	if (nfds < 0)
		return -EINVAL;
	int limit = (nfds < FD_SETSIZE) ? nfds : FD_SETSIZE;

	for (int i = 0; i < limit; i++) {
		short events = 0;
		bool watched = false;

		if (readfds != NULL && FD_ISSET(i, readfds) != 0) {
			events |= POLLIN;
			watched = true;
		}
		if (writefds != NULL && FD_ISSET(i, writefds) != 0) {
			events |= POLLOUT;
			watched = true;
		}
		if (exceptfds != NULL && FD_ISSET(i, exceptfds) != 0)
			watched = true;

		if (!watched)
			continue;
		fds[n].fd = i;
		fds[n].events = events;
		fds[n].revents = 0;
		n++;
	}

	if (timeout != NULL) {
		if (timeout->tv_sec < 0 || timeout->tv_usec < 0)
			return -EINVAL;
		to_ms = poll_timeval_ms(timeout);
	}

	ret = (n == 0) ? 0 : poll(fds, n, to_ms);
	if (readfds != NULL)
		FD_ZERO(readfds);
	if (writefds != NULL)
		FD_ZERO(writefds);
	if (exceptfds != NULL)
		FD_ZERO(exceptfds);
	if (ret <= 0)
		return ret;

	{
		int out = 0;

		for (nfds_t i = 0; i < n; i++) {
			bool set = false;

			if (fds[i].revents == 0)
				continue;

			if ((fds[i].revents & POLLIN) != 0 && readfds != NULL) {
				FD_SET(fds[i].fd, readfds);
				set = true;
			}
			if ((fds[i].revents & POLLOUT) != 0 && writefds != NULL) {
				FD_SET(fds[i].fd, writefds);
				set = true;
			}
			if ((fds[i].revents & (POLLERR | POLLHUP | POLLNVAL)) != 0 &&
			    exceptfds != NULL) {
				FD_SET(fds[i].fd, exceptfds);
				set = true;
			}
			if (set)
				out++;
		}
		return out;
	}
}
