/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief Scheduler internal interface (kernel-private)
 *
 * Ready-queue management and scheduler-global state used by the thread
 * implementation and the scheduler itself.  Public scheduler API lives
 * in <eas/sched.h>.
 */

#ifndef EAS_KERNEL_KSCHED_H
#define EAS_KERNEL_KSCHED_H

#include <eas/sched.h>
#include <eas/thread.h>
#include <stdbool.h>

/* ---- Scheduler state -----------------------------------------------------*/

/** Currently running thread (NULL before scheduler starts). */
extern struct eas_thread *g_current_thread;

/** Idle thread (always exists, lowest priority). */
extern struct eas_thread *g_idle_thread;

/**
 * @brief Next thread to switch to (set by the trap handler, consumed
 *        by the trap vector on exit).
 *
 * NULL means "stay on the current thread".  Non-NULL means "switch to
 * this thread": the trap vector saves the current sp, updates
 * g_current_thread, and loads the new sp.  The trap vector clears this
 * back to NULL after consuming it.
 */
extern struct eas_thread *g_switch_target;

/**
 * @brief Initialize scheduler data structures (ready queue, globals).
 *
 * Called from eas_kernel_init() before any thread is created.
 */
void ksched_init(void);

/* ---- Ready queue ---------------------------------------------------------*/

/**
 * @brief Insert @p thread into the ready queue by priority.
 *
 * The queue is kept sorted descending by priority value (higher =
 * more important), so the head is always the highest-priority ready
 * thread.
 */
bool ksched_add_to_ready(struct eas_thread *thread);

void ksched_add_to_delay(struct eas_thread *thread, eas_tick_t delay_ticks);

void ksched_add_to_suspend(struct eas_thread *thread);

bool ksched_wakeup(struct eas_thread *thread);

/**
 * @brief Remove @p thread from the ready queue.
 */
void ksched_remove_from_ready(struct eas_thread *thread);

bool ksched_thread_is_ready(const struct eas_thread *thread);

bool ksched_thread_is_delayed(const struct eas_thread *thread);

bool ksched_thread_is_suspended(const struct eas_thread *thread);

/**
 * @brief Pick the highest-priority ready thread (head of the queue).
 *
 * @return Best candidate, or the idle thread if the queue is empty.
 */
struct eas_thread *ksched_pick_next(void);

void ksched_resched(void);

#endif /* EAS_KERNEL_KSCHED_H */
