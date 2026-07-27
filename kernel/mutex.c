/*
 * Copyright (c) 2026 eastra contributors
 */

/**
 * @file
 * @brief Mutex with priority inheritance
 *
 * Ported from little-os wait.c; adapted to the eastra scheduler
 * (arch_irq_lock/restore, ksched_*, eas_mlist, eas_thread_set_priority).
 *
 * Priority inheritance:
 *   - On block, the holder's effective priority is raised to the
 *     blocker's if higher (mutexholder_priority_inherit).
 *   - On release, the holder's priority is recomputed as the max of
 *     its base priority and the max_priority of every mutex it still
 *     holds (current_thread_priority_disinherit).
 */

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>

#include <eas/arch.h>
#include <eas/clock.h>
#include <eas/mlist.h>
#include <eas/mutex.h>
#include <eas/thread.h>
#include <include/ksched.h>

/*
 * Raise the holder's effective priority to @p new_priority if it is
 * higher than the holder's current priority.  eas_thread_set_priority()
 * already handles removing/re-inserting the thread in the ready queue,
 * so we only call it when a real change is needed.
 */
static inline void mutexholder_priority_inherit(struct eas_mutex *mutex,
                                                uint8_t new_priority)
{
    struct eas_thread *holder = mutex->holder;

    if (holder != NULL && new_priority < holder->sched_priority)
        eas_thread_set_priority(holder, new_priority);
}

/*
 * Track the highest priority among threads waiting on @p mutex; used
 * to restore the holder's priority on release.  Priority value is
 * lower-numeric = higher-priority, so we keep the minimum.
 */
static inline void mutex_maxtaskpriority_update(struct eas_mutex *mutex,
                                                uint8_t priority)
{
    if (priority < mutex->max_priority)
        mutex->max_priority = priority;
}

/*
 * Restore the current thread's effective priority after releasing a
 * mutex: walk every mutex it still holds, take the lowest (highest-
 * priority) max_priority among them, and fall back to the thread's
 * base (init) priority if it holds nothing.
 */
static void current_thread_priority_disinherit(void)
{
    struct eas_thread *cur = g_current_thread;
    uint8_t priority = cur->init_priority;

    if (!eas_mlist_is_empty(&cur->mutex_list)) {
        struct eas_mlist_node *pos;
        eas_mlist_for_each(&cur->mutex_list, pos) {
            struct eas_mutex *m =
                eas_mlist_entry(pos, struct eas_mutex, list_node);
            if (m->max_priority < priority)
                priority = m->max_priority;
        }
    }

    if (priority != cur->sched_priority)
        eas_thread_set_priority(cur, priority);
}

static inline void mutex_reset(struct eas_mutex *mutex)
{
    mutex->lock_count = 0;
    mutex->max_priority = 0;
    mutex->holder = NULL;
    eas_mlist_node_init(&mutex->list_node);
}

int eas_mutex_init(struct eas_mutex *mutex)
{
    if (mutex == NULL)
        return -EINVAL;

    eas_mlist_init(&mutex->waiters);
    mutex->holder = NULL;
    mutex->lock_count = 0;
    mutex->max_priority = 0;
    eas_mlist_node_init(&mutex->list_node);
    return 0;
}

int eas_mutex_lock(struct eas_mutex *mutex, eas_tick_t timeout)
{
    if (mutex == NULL)
        return EINVAL;
    if (arch_in_isr())
        return EINVAL;

    struct eas_thread *current_thread = g_current_thread;
    bool wakeup = false;
    eas_tick_t pre_ticks = eas_tick_get();

    for (;;) {
        unsigned int key = arch_irq_lock();

        if (mutex->lock_count == 0) {            /* mutex is free */
            mutex->lock_count = 1;
            mutex->holder = current_thread;
            eas_mlist_prepend(&current_thread->mutex_list, &mutex->list_node);
            arch_irq_restore(key);
            return 0;
        }

        if (mutex->holder == current_thread) {   /* recursive lock */
            mutex->lock_count++;
            arch_irq_restore(key);
            return 0;
        }

        if (EAS_MUTEX_NO_WAIT == timeout) {
            arch_irq_restore(key);
            return EINVAL;
        }

        if (wakeup && (EAS_MUTEX_WAIT_FOREVER != timeout)) {
            eas_tick_t delta_ticks = eas_tick_get() - pre_ticks;
            if (!CLOCK_EXPIRED(delta_ticks, timeout)) {
                arch_irq_restore(key);
                return ETIMEDOUT;
            }
            timeout = timeout - delta_ticks;
        }

        mutexholder_priority_inherit(mutex, current_thread->sched_priority);
        eas_mlist_remove(&current_thread->state_node);
        eas_mlist_append(&mutex->waiters, &current_thread->wait_node);
        mutex_maxtaskpriority_update(mutex, current_thread->sched_priority);
        if (EAS_MUTEX_WAIT_FOREVER != timeout)
            ksched_add_to_delay(current_thread, timeout);
        eas_sched_yield();
        arch_irq_restore(key);
        wakeup = true;
    }

    return 0;
}

int eas_mutex_unlock(struct eas_mutex *mutex)
{
    if (mutex == NULL)
        return EINVAL;

    struct eas_thread *current_thread = g_current_thread;

    if (current_thread != mutex->holder)
        return EINVAL;

    bool switch_required = false;
    unsigned int key = arch_irq_lock();

    mutex->lock_count--;
    if (mutex->lock_count == 0) {
        mutex->holder = NULL;
        eas_mlist_remove(&mutex->list_node);
        current_thread_priority_disinherit();

        /* Wake one waiter (FIFO); it will acquire the mutex on its
         * next loop iteration. */
        struct eas_mlist_node *node = eas_mlist_peek_head(&mutex->waiters);
        if (node != NULL) {
            struct eas_thread *thread =
                eas_mlist_entry(node, struct eas_thread, wait_node);
            switch_required = ksched_wakeup(thread);
        }

        mutex_reset(mutex);

        if (switch_required)
            eas_sched_yield();
    }

    arch_irq_restore(key);
    return 0;
}
