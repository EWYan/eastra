/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * NimBLE NPL porting layer for the eastra kernel.
 *
 * The NimBLE Porting Layer abstracts the OS services the stack
 * needs: event queues, callouts, mutexes, semaphores and time.
 * This header maps them onto the eas_* kernel primitives (the
 * shape mirrors porting/npl/freertos in the upstream tree):
 *
 *   eventq    mlist of queued events + counting semaphore
 *   callout   one-shot eas_timer posting an event to the eventq
 *   mutex     eas_mutex (recursive, priority inheritance)
 *   sem       eas_sem (give is ISR-safe)
 *   time      eas_tick_get
 *
 * Complex primitives live in port/npl_os_eas.c; the rest is static
 * inline below.
 */

#ifndef NIMBLE_NPL_OS_EAS_H
#define NIMBLE_NPL_OS_EAS_H

#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <eas/clock.h>
#include <eas/mlist.h>
#include <eas/mutex.h>
#include <eas/semaphore.h>
#include <eas/thread.h>
#include <eas/timer.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BLE_NPL_OS_ALIGNMENT 4

#define BLE_NPL_TIME_FOREVER ((ble_npl_time_t) - 1)

typedef uint32_t ble_npl_time_t;
typedef int32_t ble_npl_stime_t;

struct ble_npl_event {
	struct mlist_node q_node; /**< Eventq link (while queued) */
	bool queued;
	ble_npl_event_fn *fn;
	void *arg;
};

struct ble_npl_eventq {
	struct mlist list;  /**< Queued ble_npl_event.q_node */
	struct eas_sem sem; /**< Posted on put, consumed on get */
};

struct ble_npl_callout {
	struct eas_timer timer;
	struct ble_npl_eventq *evq;
	struct ble_npl_event ev;
	bool active;
};

struct ble_npl_mutex {
	struct eas_mutex mu;
};

struct ble_npl_sem {
	struct eas_sem sem;
};

/* Implemented in port/npl_os_eas.c (need global state or shared
 * helpers); the inline wrappers below call them. */
struct ble_npl_event *npl_eas_eventq_get(struct ble_npl_eventq *evq, ble_npl_time_t tmo);
void npl_eas_eventq_put(struct ble_npl_eventq *evq, struct ble_npl_event *ev);
void npl_eas_eventq_remove(struct ble_npl_eventq *evq, struct ble_npl_event *ev);
void npl_eas_callout_init(struct ble_npl_callout *co, struct ble_npl_eventq *evq,
			  ble_npl_event_fn *ev_cb, void *ev_arg);

static inline bool ble_npl_os_started(void)
{
	/* The stack is only ever brought up from a running thread. */
	return true;
}

static inline void *ble_npl_get_current_task_id(void)
{
	return eas_thread_current();
}

static inline void ble_npl_eventq_init(struct ble_npl_eventq *evq)
{
	mlist_init(&evq->list);
	eas_sem_init(&evq->sem, 0, 0xFFFF);
}

static inline struct ble_npl_event *ble_npl_eventq_get(struct ble_npl_eventq *evq,
						       ble_npl_time_t tmo)
{
	return npl_eas_eventq_get(evq, tmo);
}

static inline void ble_npl_eventq_put(struct ble_npl_eventq *evq, struct ble_npl_event *ev)
{
	npl_eas_eventq_put(evq, ev);
}

static inline void ble_npl_eventq_remove(struct ble_npl_eventq *evq, struct ble_npl_event *ev)
{
	npl_eas_eventq_remove(evq, ev);
}

static inline void ble_npl_event_run(struct ble_npl_event *ev)
{
	ev->fn(ev);
}

static inline bool ble_npl_eventq_is_empty(struct ble_npl_eventq *evq)
{
	return mlist_is_empty(&evq->list);
}

static inline void ble_npl_event_init(struct ble_npl_event *ev, ble_npl_event_fn *fn, void *arg)
{
	memset(ev, 0, sizeof(*ev));
	ev->fn = fn;
	ev->arg = arg;
}

static inline bool ble_npl_event_is_queued(struct ble_npl_event *ev)
{
	return ev->queued;
}

static inline void *ble_npl_event_get_arg(struct ble_npl_event *ev)
{
	return ev->arg;
}

static inline void ble_npl_event_set_arg(struct ble_npl_event *ev, void *arg)
{
	ev->arg = arg;
}

static inline ble_npl_error_t ble_npl_mutex_init(struct ble_npl_mutex *mu)
{
	return eas_mutex_init(&mu->mu) == 0 ? BLE_NPL_OK : BLE_NPL_ENOMEM;
}

static inline ble_npl_error_t ble_npl_mutex_pend(struct ble_npl_mutex *mu, ble_npl_time_t timeout)
{
	int rc = eas_mutex_lock(&mu->mu, (eas_tick_t)timeout);

	if (rc == 0)
		return BLE_NPL_OK;
	if (rc == -ETIMEDOUT)
		return BLE_NPL_TIMEOUT;
	return BLE_NPL_EINVAL;
}

static inline ble_npl_error_t ble_npl_mutex_release(struct ble_npl_mutex *mu)
{
	return eas_mutex_unlock(&mu->mu) == 0 ? BLE_NPL_OK : BLE_NPL_BAD_MUTEX;
}

static inline ble_npl_error_t ble_npl_sem_init(struct ble_npl_sem *sem, uint16_t tokens)
{
	return eas_sem_init(&sem->sem, tokens, 0xFFFF) == 0 ? BLE_NPL_OK : BLE_NPL_ENOMEM;
}

static inline ble_npl_error_t ble_npl_sem_pend(struct ble_npl_sem *sem, ble_npl_time_t timeout)
{
	int rc = eas_sem_take(&sem->sem, (eas_tick_t)timeout);

	if (rc == 0)
		return BLE_NPL_OK;
	if (rc == -ETIMEDOUT)
		return BLE_NPL_TIMEOUT;
	return BLE_NPL_EINVAL;
}

static inline ble_npl_error_t ble_npl_sem_release(struct ble_npl_sem *sem)
{
	return eas_sem_give(&sem->sem) == 0 ? BLE_NPL_OK : BLE_NPL_EINVAL;
}

static inline uint16_t ble_npl_sem_get_count(struct ble_npl_sem *sem)
{
	return (uint16_t)sem->sem.count;
}

static inline void ble_npl_callout_init(struct ble_npl_callout *co, struct ble_npl_eventq *evq,
					ble_npl_event_fn *ev_cb, void *ev_arg)
{
	npl_eas_callout_init(co, evq, ev_cb, ev_arg);
}

ble_npl_error_t npl_eas_callout_reset(struct ble_npl_callout *co, ble_npl_time_t ticks);

static inline ble_npl_error_t ble_npl_callout_reset(struct ble_npl_callout *co,
						    ble_npl_time_t ticks)
{
	return npl_eas_callout_reset(co, ticks);
}

static inline void ble_npl_callout_stop(struct ble_npl_callout *co)
{
	eas_timer_stop(&co->timer);
	co->active = false;
}

static inline bool ble_npl_callout_is_active(struct ble_npl_callout *co)
{
	return co->active;
}

static inline ble_npl_time_t ble_npl_callout_get_ticks(struct ble_npl_callout *co)
{
	return co->timer.expire_ticks;
}

static inline uint32_t ble_npl_callout_remaining_ticks(struct ble_npl_callout *co,
						       ble_npl_time_t time)
{
	uint32_t expire = co->timer.expire_ticks;

	return expire > time ? expire - time : 0;
}

static inline void ble_npl_callout_set_arg(struct ble_npl_callout *co, void *arg)
{
	co->ev.arg = arg;
}

static inline ble_npl_time_t ble_npl_time_get(void)
{
	return eas_tick_get();
}

static inline ble_npl_error_t ble_npl_time_ms_to_ticks(uint32_t ms, ble_npl_time_t *out_ticks)
{
	uint64_t ticks = ((uint64_t)ms * EAS_TICKS_PER_SEC) / 1000u;

	if (ticks > UINT32_MAX)
		return BLE_NPL_EINVAL;
	*out_ticks = (ble_npl_time_t)ticks;
	return BLE_NPL_OK;
}

static inline ble_npl_error_t ble_npl_time_ticks_to_ms(ble_npl_time_t ticks, uint32_t *out_ms)
{
	uint64_t ms = ((uint64_t)ticks * 1000u) / EAS_TICKS_PER_SEC;

	if (ms > UINT32_MAX)
		return BLE_NPL_EINVAL;
	*out_ms = (uint32_t)ms;
	return BLE_NPL_OK;
}

static inline ble_npl_time_t ble_npl_time_ms_to_ticks32(uint32_t ms)
{
	return (ble_npl_time_t)(((uint64_t)ms * EAS_TICKS_PER_SEC) / 1000u);
}

static inline uint32_t ble_npl_time_ticks_to_ms32(ble_npl_time_t ticks)
{
	return (uint32_t)(((uint64_t)ticks * 1000u) / EAS_TICKS_PER_SEC);
}

static inline void ble_npl_time_delay(ble_npl_time_t ticks)
{
	eas_thread_sleep(ble_npl_time_ticks_to_ms32(ticks));
}

uint32_t npl_eas_hw_enter_critical(void);
void npl_eas_hw_exit_critical(uint32_t ctx);
bool npl_eas_hw_is_in_critical(void);

static inline uint32_t ble_npl_hw_enter_critical(void)
{
	return npl_eas_hw_enter_critical();
}

static inline void ble_npl_hw_exit_critical(uint32_t ctx)
{
	npl_eas_hw_exit_critical(ctx);
}

static inline bool ble_npl_hw_is_in_critical(void)
{
	return npl_eas_hw_is_in_critical();
}

#ifdef __cplusplus
}
#endif

#endif /* NIMBLE_NPL_OS_EAS_H */
