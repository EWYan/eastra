/*
 * Copyright (c) 2026 eastra contributors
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

#include <eas/thread.h>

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
 * The queue is kept sorted ascending by priority value (0 = highest),
 * so the head is always the highest-priority ready thread.
 */
void ksched_add_to_ready(struct eas_thread *thread);

/**
 * @brief Remove @p thread from the ready queue.
 */
void ksched_remove_from_ready(struct eas_thread *thread);

/**
 * @brief Pick the highest-priority ready thread (head of the queue).
 *
 * @return Best candidate, or the idle thread if the queue is empty.
 */
struct eas_thread *ksched_pick_next(void);

/**
 * @brief Scheduler yield logic (re-queue current + pick next).
 *
 * Re-queues the current thread at its priority level and selects the
 * next thread to run.  This is the scheduling decision part of a
 * yield; the actual register save/restore / sp switch is performed by
 * the trap handler (on a real arch) or the host stub.
 *
 * @return The next thread to switch to (never NULL; idle at worst).
 *         May equal @ref g_current_thread if no other thread is ready.
 */
struct eas_thread *ksched_do_yield(void);

#endif /* EAS_KERNEL_KSCHED_H */
