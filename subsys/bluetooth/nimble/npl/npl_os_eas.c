/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * NimBLE NPL implementation on the eastra kernel.
 *
 * Event queues are an mlist of events plus a counting semaphore:
 * producers append under a short critical section (thread or ISR)
 * and give the semaphore; the single consumer takes the semaphore
 * and pops the head.  Unlike the FreeRTOS port's drain-and-refill
 * workaround for queue removal, mlist_remove() unlinks an event in
 * O(1).
 *
 * Callouts are one-shot eas_timers whose expiry (tick ISR context)
 * posts the callout's event to its event queue -- the Mynewt
 * os_callout semantics NimBLE is written against.
 */

#include <assert.h>

#include <eas/kernel.h>
#include <eas/sys/printk.h>

#include "nimble/nimble_npl.h"
#include <eas/log.h>

EAS_LOG_REGISTER(bt_npl, CONFIG_BLUETOOTH_LOG_LEVEL);

extern volatile unsigned int g_isr_nest_count;

static bool in_isr(void)
{
	return g_isr_nest_count > 0;
}

/* ---- event queues -------------------------------------------------- */

struct ble_npl_event *npl_eas_eventq_get(struct ble_npl_eventq *evq, ble_npl_time_t tmo)
{
	eas_tick_t timeout = (eas_tick_t)tmo;

	assert(!in_isr());

	for (;;) {
		if (eas_sem_take(&evq->sem, timeout) != 0)
			return NULL;

		unsigned int key = eas_enter_critical();

		struct mlist_node *node = mlist_remove_head(&evq->list);

		eas_exit_critical(key);

		if (node != NULL) {
			struct ble_npl_event *ev;

			ev = mlist_entry(node, struct ble_npl_event, q_node);
			ev->queued = false;
			return ev;
		}

		/* A racing eventq_remove() unlinked the event after
		 * its semaphore token was counted; drain the excess
		 * token and retry without further waiting. */
		timeout = EAS_SEM_NO_WAIT;
	}
}

void npl_eas_eventq_put(struct ble_npl_eventq *evq, struct ble_npl_event *ev)
{
	unsigned int key = eas_enter_critical();

	if (!ev->queued) {
		ev->queued = true;
		mlist_append(&evq->list, &ev->q_node);
		eas_sem_give(&evq->sem);
	}
	eas_exit_critical(key);
}

void npl_eas_eventq_remove(struct ble_npl_eventq *evq, struct ble_npl_event *ev)
{
	unsigned int key = eas_enter_critical();

	if (ev->queued && mlist_node_in(&ev->q_node, &evq->list)) {
		mlist_remove(&ev->q_node);
		ev->queued = false;
	}
	eas_exit_critical(key);
}

/* ---- callouts ------------------------------------------------------ */

static void callout_timer_expired(void *arg)
{
	struct ble_npl_callout *co = arg;

	co->active = false;
	if (co->evq) {
		npl_eas_eventq_put(co->evq, &co->ev);
	} else {
		co->ev.fn(&co->ev);
	}
}

void npl_eas_callout_init(struct ble_npl_callout *co, struct ble_npl_eventq *evq,
			  ble_npl_event_fn *ev_cb, void *ev_arg)
{
	memset(co, 0, sizeof(*co));
	eas_timer_init(&co->timer, callout_timer_expired, co);
	co->evq = evq;
	ble_npl_event_init(&co->ev, ev_cb, ev_arg);
}

ble_npl_error_t npl_eas_callout_reset(struct ble_npl_callout *co, ble_npl_time_t ticks)
{
	if (ticks == 0)
		ticks = 1;

	eas_timer_start(&co->timer, (eas_tick_t)ticks);
	co->active = true;

	return BLE_NPL_OK;
}

/* ---- critical sections --------------------------------------------- */

static volatile unsigned int s_critical_nesting;

uint32_t npl_eas_hw_enter_critical(void)
{
	uint32_t ctx = eas_enter_critical();

	s_critical_nesting++;
	return ctx;
}

void npl_eas_hw_exit_critical(uint32_t ctx)
{
	if (s_critical_nesting > 0)
		s_critical_nesting--;
	eas_exit_critical(ctx);
}

bool npl_eas_hw_is_in_critical(void)
{
	return s_critical_nesting > 0;
}

/* ---- newlib runtime bits ------------------------------------------- */

/**
 * assert() backing for the toolchain's assert.h.  NimBLE asserts
 * on contract violations; stop the world loudly rather than run
 * with corrupted state.
 */
void __assert_func(const char *file, int line, const char *func, const char *failedexpr)
{
	EAS_LOG_ERR(bt_npl, "assertion \"%s\" failed: file \"%s\", line %d, func: %s", failedexpr,
		    file, line, func);

	unsigned int key = eas_enter_critical();

	(void)key;
	for (;;)
		;
}
