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
#include <eas/mlist.h>
#include <eas/timer.h>
#include <eas/arch.h>
#include <stdbool.h>
#include "eas/clock.h"
#include "include/ksched.h"

/* ---- Global state -------------------------------------------------------*/

/** Ready queue (priority-ordered doubly-linked list). */
static struct eas_mlist g_ready_list = EAS_MLIST_INIT(g_ready_list);
static struct eas_mlist g_delay_list = EAS_MLIST_INIT(g_delay_list);
static struct eas_mlist g_suspened_list = EAS_MLIST_INIT(g_suspened_list);

static unsigned int g_sched_lock_count;
static unsigned int g_resched_needed;

static struct eas_timer g_sched_timer;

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
        eas_sched_yield();
    }
}

static void ksched_process_delay_list(void)
{
    eas_tick_t cur_ticks = eas_tick_get();
    struct eas_mlist_node *pos;
    struct eas_mlist_node *tmp;
    bool switch_required = false;

    eas_mlist_for_each_safe(&g_delay_list, pos, tmp) {
        struct eas_thread *thread =
            eas_mlist_entry(pos, struct eas_thread, state_node);
        if (CLOCK_EXPIRED(thread->expire_ticks, cur_ticks)) {
            eas_mlist_remove(&thread->state_node);

            if (eas_mlist_node_in_list(&thread->wait_node))
                eas_mlist_remove(&thread->wait_node);
            
            if (ksched_add_to_ready(thread) && !switch_required)
                switch_required = true;
        } else {
            break;
        }
    }

    if (switch_required)
        eas_sched_yield();
}

static void ksched_timer_handler(void *arg)
{
    (void) arg;

    eas_timer_start(&g_sched_timer, 1);
    ksched_process_delay_list();
}

static void ksched_timer_init(void)
{
    eas_timer_init(&g_sched_timer, ksched_timer_handler, NULL);

    eas_timer_start(&g_sched_timer, 1);
}

/* ---- Init ---------------------------------------------------------------*/

void ksched_init(void)
{
    g_current_thread = NULL;
    g_idle_thread = NULL;

    ksched_timer_init();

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

bool ksched_add_to_ready(struct eas_thread *thread)
{
    if (g_sched_lock_count > 0) {
        ksched_add_to_suspend(thread);
        return false;
    }

    /* Insert by priority: find first node with lower priority (higher
     * numeric value) and insert before it.  This keeps the list sorted
     * ascending, head = highest priority. */
    struct eas_mlist_node *pos;

    eas_mlist_for_each(&g_ready_list, pos) {
        struct eas_thread *t =
            eas_mlist_entry(pos, struct eas_thread, state_node);
        if (t->sched_priority > thread->sched_priority)
            break;
    }
    eas_mlist_insert_before(&g_ready_list, pos, &thread->state_node);

    if (g_current_thread != NULL &&
        thread->sched_priority < g_current_thread->sched_priority) {
        return true;
    }

    return false;
}

void ksched_add_to_delay(struct eas_thread *thread, eas_tick_t delay_ticks)
{
    struct eas_mlist_node *pos;

    thread->expire_ticks = eas_tick_get() + delay_ticks;

    eas_mlist_for_each(&g_delay_list, pos) {
        struct eas_thread *t =
            eas_mlist_entry(pos, struct eas_thread, state_node);
        if (CLOCK_EXPIRED(thread->expire_ticks, t->expire_ticks))
            break;
    }
    eas_mlist_insert_before(&g_delay_list, pos, &thread->state_node);
}

void ksched_add_to_suspend(struct eas_thread *thread)
{
    eas_mlist_append(&g_suspened_list, &thread->state_node);
}

bool ksched_wakeup(struct eas_thread *thread)
{
    if (eas_mlist_node_in_list(&thread->wait_node)) {
        eas_mlist_remove(&thread->wait_node);
    }
    if(ksched_thread_is_delayed(thread)) {
        eas_mlist_remove(&thread->state_node);
    }
    if(ksched_thread_is_suspended(thread)) {
        eas_mlist_remove(&thread->state_node);
    }
    return ksched_add_to_ready(thread);
}

void ksched_remove_from_ready(struct eas_thread *thread)
{
    eas_mlist_remove(&thread->state_node);
}

bool ksched_thread_is_ready(const struct eas_thread *thread)
{
    return eas_mlist_node_in(&thread->state_node, &g_ready_list);
}

bool ksched_thread_is_delayed(const struct eas_thread *thread)
{
    return eas_mlist_node_in(&thread->state_node, &g_delay_list);
}

bool ksched_thread_is_suspended(const struct eas_thread *thread)
{
    return eas_mlist_node_in(&thread->state_node, &g_suspened_list);
}

struct eas_thread *ksched_pick_next(void)
{
    struct eas_mlist_node *node = eas_mlist_peek_head(&g_ready_list);
    if (node == NULL)
        return g_idle_thread;
    return eas_mlist_entry(node, struct eas_thread, state_node);
}

void ksched_resched(void)
{
    struct eas_thread *current = g_current_thread;

    if (current != NULL && current != g_idle_thread &&
        ksched_thread_is_ready(current)) {
        ksched_remove_from_ready(current);
        ksched_add_to_ready(current);
    }

    struct eas_thread *next = ksched_pick_next();
    g_switch_target = (next != current) ? next : NULL;
}

void eas_sched_lock(void)
{
    unsigned int key = arch_irq_lock();
    g_sched_lock_count++;
    arch_irq_restore(key);
}

void eas_sched_unlock(void)
{
    unsigned int key = arch_irq_lock();
    bool need_resched = false;

    if (g_sched_lock_count > 0) {
        g_sched_lock_count--;
        if (g_sched_lock_count == 0) {

            if (g_resched_needed == 1) {
                g_resched_needed = 0;
                need_resched = true;
            } 
    
            struct eas_mlist_node *pos;
            struct eas_mlist_node *tmp;
            eas_mlist_for_each_safe(&g_suspened_list, pos, tmp) {
                struct eas_thread *thread =
                    eas_mlist_entry(pos, struct eas_thread, state_node);
                eas_mlist_remove(&thread->state_node);
                if (ksched_add_to_ready(thread) && !need_resched) {
                    need_resched = true;
                }
            }
        }
    }
    
    if (need_resched) {
        eas_sched_yield();
    }

    arch_irq_restore(key);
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


