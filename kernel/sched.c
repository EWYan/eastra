/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief Scheduler internals
 *
 * Ready-queue management and scheduler-global state.  The ready queue
 * is kept static to this translation unit so only the @ref ksched_*
 * interface can touch it.
 */

#include <eas/config.h>
#include <eas/thread.h>
#include <eas/mlist.h>
#include <eas/arch.h>
#include <stdbool.h>
#include "eas/clock.h"
#include "sched.h"

/* ---- Global state -------------------------------------------------------*/

/** Ready queue (priority-ordered doubly-linked list). */
static struct mlist g_ready_list;
static struct mlist g_delay_list;
/* Deferred-ready lot: threads readied while preemption is locked
 * (see ksched_add_to_ready).  Not related to eas_thread_suspend(). */
static struct mlist g_suspended_list;
/* Threads parked by eas_thread_suspend() / eas_thread_exit() until
 * eas_thread_resume() (or, for exited threads, the idle reaper)
 * picks them up. */
static struct mlist g_stopped_list;

static unsigned int g_sched_lock_count;
static unsigned int g_resched_needed;

struct eas_thread *g_current_thread;

struct eas_thread *g_idle_thread;

/**
 * @brief Next thread to switch to (set by trap handler, consumed by
 *        trap_vector.S).
 *
 * NULL means "no switch requested" -- the trap vector leaves the
 * current thread running.  Non-NULL means "switch to this thread":
 * the trap vector saves the current sp into g_current_thread->sp,
 * updates g_current_thread, and loads sp from this thread.
 */
struct eas_thread *g_switch_target;

/* ---- Idle thread --------------------------------------------------------*/

static struct eas_thread g_idle_tcb;
static char g_idle_stack[CONFIG_IDLE_STACK_SIZE];

static void idle_entry(void *arg)
{
	(void)arg;
	for (;;) {
		/* Wait for an interrupt (timer / external), then yield so any
		 * thread readied by the ISR gets to run.  wfi returns with
		 * interrupts enabled and the scheduler will pick the highest
		 * priority ready thread -- which is the idle thread only when
		 * there is truly nothing else to do. */
		arch_cpu_idle();
		/* Reclaim threads that exited since the last pass: their
		 * stacks cannot be freed by themselves (see eas_thread_exit),
		 * so the idle thread does it once they are dormant. */
		kthread_reap();
		eas_sched_yield();
	}
}

/* ---- Tick ----------------------------------------------------------------*/

/* Per-tick delay-list processing, called straight from the kernel
 * clock ISR (clock.c).  Formerly this ran through a 1-tick
 * self-rearming ktimer, which cost every tick two timer-list
 * operations and a nested IRQ lock just to end up here anyway. */
void ksched_tick(void)
{
	struct mlist_node *pos;
	struct mlist_node *tmp;
	bool switch_required = false;

	/* Fast path: most ticks wake nobody, and an empty list needs
	 * neither the counter read nor the walk. */
	if (mlist_is_empty(&g_delay_list))
		return;

	eas_tick_t cur_ticks = eas_tick_get();

	mlist_for_each_safe(&g_delay_list, pos, tmp) {
		struct eas_thread *thread = mlist_entry(pos, struct eas_thread, state_node);
		if (CLOCK_EXPIRED(thread->expire_ticks, cur_ticks)) {
			mlist_remove(&thread->state_node);

			if (mlist_node_in_list(&thread->wait_node))
				mlist_remove(&thread->wait_node);

			if (ksched_add_to_ready(thread) && !switch_required)
				switch_required = true;
		} else {
			break;
		}
	}

	if (switch_required)
		eas_sched_yield();
}

/* ---- Init ---------------------------------------------------------------*/

void ksched_init(void)
{
	mlist_init(&g_ready_list);
	mlist_init(&g_delay_list);
	mlist_init(&g_suspended_list);
	mlist_init(&g_stopped_list);

	g_current_thread = NULL;
	g_idle_thread = NULL;

	/* Create the idle thread, then pull it out of the ready queue:
	 * it is returned directly by ksched_pick_next() when the queue
	 * is empty, so it must not appear in the queue itself. */
	g_idle_thread = eas_thread_create(&g_idle_tcb, "idle", EAS_THREAD_PRIO_IDLE, g_idle_stack,
					  sizeof(g_idle_stack), idle_entry, NULL);
	if (g_idle_thread != NULL)
		ksched_remove_from_ready(g_idle_thread);
}

/* ---- Ready queue --------------------------------------------------------*/

bool ksched_add_to_ready(struct eas_thread *thread)
{
	if (g_sched_lock_count > 0) {
		ksched_add_to_suspend(thread);
		return false;
	}

	/* Insert by priority: find first node with lower priority (lower
	 * numeric value) and insert before it.  This keeps the list sorted
	 * descending, head = highest priority. */
	struct mlist_node *pos;

	mlist_for_each(&g_ready_list, pos) {
		struct eas_thread *t = mlist_entry(pos, struct eas_thread, state_node);
		if (t->sched_priority < thread->sched_priority)
			break;
	}
	mlist_insert_before(&g_ready_list, pos, &thread->state_node);

	if (g_current_thread != NULL && thread->sched_priority > g_current_thread->sched_priority) {
		return true;
	}

	return false;
}

void ksched_add_to_delay(struct eas_thread *thread, eas_tick_t delay_ticks)
{
	struct mlist_node *pos;

	thread->expire_ticks = eas_tick_get() + delay_ticks;

	mlist_for_each(&g_delay_list, pos) {
		struct eas_thread *t = mlist_entry(pos, struct eas_thread, state_node);
		if (CLOCK_EXPIRED(thread->expire_ticks, t->expire_ticks))
			break;
	}
	mlist_insert_before(&g_delay_list, pos, &thread->state_node);
}

void ksched_add_to_suspend(struct eas_thread *thread)
{
	mlist_append(&g_suspended_list, &thread->state_node);
}

bool ksched_wakeup(struct eas_thread *thread)
{
	if (mlist_node_in_list(&thread->wait_node)) {
		mlist_remove(&thread->wait_node);
	}

	if (mlist_node_in_list(&thread->state_node)) {
		mlist_remove(&thread->state_node);
	}
	return ksched_add_to_ready(thread);
}

void ksched_remove_from_ready(struct eas_thread *thread)
{
	mlist_remove(&thread->state_node);
}

bool ksched_thread_is_ready(const struct eas_thread *thread)
{
	return mlist_node_in(&thread->state_node, &g_ready_list);
}

bool ksched_thread_is_delayed(const struct eas_thread *thread)
{
	return mlist_node_in(&thread->state_node, &g_delay_list);
}

bool ksched_thread_is_suspended(const struct eas_thread *thread)
{
	return mlist_node_in(&thread->state_node, &g_suspended_list);
}

bool ksched_thread_is_stopped(const struct eas_thread *thread)
{
	return mlist_node_in(&thread->state_node, &g_stopped_list);
}

void ksched_detach_thread(struct eas_thread *thread)
{
	/* Unlink from whatever the thread is currently parked on --
	 * mlist_remove resolves the owning list via the node itself, so
	 * one code path covers the ready queue, the delay list, the
	 * deferred-ready lot, the stopped list and any IPC waiters
	 * list. */
	if (mlist_node_in_list(&thread->wait_node))
		mlist_remove(&thread->wait_node);
	if (mlist_node_in_list(&thread->state_node))
		mlist_remove(&thread->state_node);
}

bool ksched_stop_thread(struct eas_thread *thread)
{
	bool was_current = (thread == g_current_thread);

	ksched_detach_thread(thread);
	mlist_append(&g_stopped_list, &thread->state_node);
	return was_current;
}

bool ksched_unpark_thread(struct eas_thread *thread)
{
	if (!ksched_thread_is_stopped(thread))
		return false;

	mlist_remove(&thread->state_node);
	return ksched_add_to_ready(thread);
}

struct eas_thread *ksched_pick_next(void)
{
	struct mlist_node *node = mlist_peek_head(&g_ready_list);
	if (node == NULL)
		return g_idle_thread;
	return mlist_entry(node, struct eas_thread, state_node);
}

void ksched_resched(void)
{
	struct eas_thread *current = g_current_thread;

	if (current != NULL && current != g_idle_thread && ksched_thread_is_ready(current)) {
		ksched_remove_from_ready(current);
		ksched_add_to_ready(current);
	}

	struct eas_thread *next = ksched_pick_next();
	g_switch_target = (next != current) ? next : NULL;
}

void eas_sched_lock(void)
{
	unsigned int key = eas_enter_critical();
	g_sched_lock_count++;
	eas_exit_critical(key);
}

void eas_sched_unlock(void)
{
	unsigned int key = eas_enter_critical();
	bool need_resched = false;

	if (g_sched_lock_count > 0) {
		g_sched_lock_count--;
		if (g_sched_lock_count == 0) {
			if (g_resched_needed == 1) {
				g_resched_needed = 0;
				need_resched = true;
			}

			struct mlist_node *pos;
			struct mlist_node *tmp;
			mlist_for_each_safe(&g_suspended_list, pos, tmp) {
				struct eas_thread *thread =
					mlist_entry(pos, struct eas_thread, state_node);
				mlist_remove(&thread->state_node);
				if (ksched_add_to_ready(thread) && !need_resched) {
					need_resched = true;
				}
			}
		}
	}

	if (need_resched) {
		eas_sched_yield();
	}

	eas_exit_critical(key);
}

bool eas_sched_locked(void)
{
	return g_sched_lock_count > 0;
}

void eas_sched_yield(void)
{
	if (g_sched_lock_count > 0) {
		g_resched_needed = 1;
		return;
	}

	if (arch_in_isr())
		ksched_resched();
	else
		arch_syscall_yield();
}
