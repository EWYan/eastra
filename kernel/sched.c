/*
 * Copyright (c) 2026 eastra contributors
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
#include <eas/list.h>
#include <eas/arch.h>
#include "include/ksched.h"

/* ---- Global state -------------------------------------------------------*/

/** Ready queue (priority-ordered doubly-linked list). */
static struct eas_list g_ready_list = EAS_LIST_INIT(g_ready_list);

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
static char g_idle_stack[CONFIG_EAS_IDLE_STACK_SIZE];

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
        eas_thread_yield();
    }
}

/* ---- Init ---------------------------------------------------------------*/

void ksched_init(void)
{
    g_current_thread = NULL;
    g_idle_thread = NULL;
    eas_list_init(&g_ready_list);

    /* Create the idle thread, then pull it out of the ready queue:
     * it is returned directly by ksched_pick_next() when the queue
     * is empty, so it must not appear in the queue itself. */
    g_idle_thread = eas_thread_create(&g_idle_tcb, "idle",
                                      EAS_THREAD_PRIO_IDLE,
                                      g_idle_stack, sizeof(g_idle_stack),
                                      idle_entry, NULL);
    if (g_idle_thread != NULL)
        ksched_remove_from_ready(g_idle_thread);
}

/* ---- Ready queue --------------------------------------------------------*/

void ksched_add_to_ready(struct eas_thread *thread)
{
    /* Insert by priority: find first node with lower priority (higher
     * numeric value) and insert before it.  This keeps the list sorted
     * ascending, head = highest priority. */
    struct eas_list_node *pos;

    eas_list_for_each(&g_ready_list, pos) {
        struct eas_thread *t =
            eas_list_entry(pos, struct eas_thread, state_node);
        if (t->sched_priority > thread->sched_priority)
            break;
    }
    eas_list_insert_before(&g_ready_list, pos, &thread->state_node);
}

void ksched_remove_from_ready(struct eas_thread *thread)
{
    if (eas_list_node_in(&thread->state_node, &g_ready_list))
        eas_list_remove(&thread->state_node);
}

struct eas_thread *ksched_pick_next(void)
{
    struct eas_list_node *node = eas_list_peek_head(&g_ready_list);
    if (node == NULL)
        return g_idle_thread;
    return eas_list_entry(node, struct eas_thread, state_node);
}

struct eas_thread *ksched_do_yield(void)
{
    struct eas_thread *curr = g_current_thread;

    if (curr == NULL) {
        /* Scheduler not started yet; pick the first thread. */
        return ksched_pick_next();
    }

    /* Re-queue the current thread at its priority level. */
    ksched_remove_from_ready(curr);
    ksched_add_to_ready(curr);

    return ksched_pick_next();
}
