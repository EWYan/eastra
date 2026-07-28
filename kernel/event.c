/*
 * Copyright (c) 2026 eastra contributors
 */

/**
 * @file
 * @brief Event group with bit-pattern wait/set
 *
 * Ported from little-os wait.c; adapted to the eastra scheduler
 * (arch_irq_lock/restore, eas_mlist, ksched_*, eas_sched_yield,
 * CLOCK_EXPIRED).
 *
 * Each waiter records its bit pattern and option on the thread itself
 * (event_flags / event_option) so eas_event_set() can re-evaluate the
 * match condition for every blocked thread.
 */

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>

#include <eas/arch.h>
#include <eas/clock.h>
#include <eas/event.h>
#include <eas/mlist.h>
#include <eas/thread.h>
#include <include/ksched.h>

/*
 * Test whether @p current satisfies the wait condition described by
 * @p option / @p event_bits.  Returns true if the caller should stop
 * waiting.
 */
static bool event_match(uint32_t current, uint32_t event_bits, uint8_t option)
{
    if (option & EAS_EVENT_AND)
        return (current & event_bits) == event_bits;
    return (current & event_bits) != 0;
}

int eas_event_init(struct eas_event *event)
{
    if (event == NULL)
        return -EINVAL;

    eas_mlist_init(&event->waiters);
    event->event_flag = 0;
    return 0;
}

int eas_event_wait(struct eas_event *event,
                   uint32_t event_bits,
                   uint8_t option,
                   uint32_t *current_event,
                   eas_tick_t timeout)
{
    if (event == NULL)
        return EINVAL;
    if (arch_in_isr())
        return EINVAL;

    struct eas_thread *cur = g_current_thread;
    bool wakeup = false;
    eas_tick_t pre_ticks = eas_tick_get();

    for (;;) {
        unsigned int key = arch_irq_lock();

        if (event_match(event->event_flag, event_bits, option)) {
            if (current_event != NULL)
                *current_event = event->event_flag;
            if (option & EAS_EVENT_CLEAR)
                event->event_flag &= ~event_bits;
            arch_irq_restore(key);
            return 0;
        }

        if (EAS_EVENT_NO_WAIT == timeout) {
            arch_irq_restore(key);
            return EINVAL;
        }

        if (wakeup && (EAS_EVENT_WAIT_FOREVER != timeout)) {
            eas_tick_t delta_ticks = eas_tick_get() - pre_ticks;
            if (!CLOCK_EXPIRED(delta_ticks, timeout)) {
                arch_irq_restore(key);
                return ETIMEDOUT;
            }
            timeout = timeout - delta_ticks;
        }

        /* Stash the wait parameters on the thread so eas_event_set()
         * can re-check the condition when bits are raised. */
        cur->event_flags = event_bits;
        cur->event_option = option;

        eas_mlist_remove(&cur->state_node);
        eas_mlist_append(&event->waiters, &cur->wait_node);
        if (EAS_EVENT_WAIT_FOREVER != timeout)
            ksched_add_to_delay(cur, timeout);
        eas_sched_yield();
        arch_irq_restore(key);
        wakeup = true;
    }

    return 0;
}

int eas_event_set(struct eas_event *event, uint32_t event_bits, uint8_t option)
{
    if (event == NULL)
        return -EINVAL;

    bool switch_required = false;
    unsigned int key = arch_irq_lock();

    /* Update the flag word.  EAS_EVENT_AND clears bits (ANDs the
     * complement); EAS_EVENT_OR sets bits. */
    if (option & EAS_EVENT_AND)
        event->event_flag &= ~event_bits;
    else
        event->event_flag |= event_bits;

    /* Wake every waiter whose condition is now satisfied.  Bits are
     * cleared by the waiter itself on successful return (when
     * EAS_EVENT_CLEAR was requested), not here, so that multiple
     * waiters sharing a bit can all observe it before it is cleared. */
    if (!eas_mlist_is_empty(&event->waiters)) {
        struct eas_mlist_node *pos;
        struct eas_mlist_node *tmp;
        eas_mlist_for_each_safe(&event->waiters, pos, tmp) {
            struct eas_thread *t =
                eas_mlist_entry(pos, struct eas_thread, wait_node);

            if (!event_match(event->event_flag, t->event_flags,
                             t->event_option))
                continue;

            if (ksched_wakeup(t))
                switch_required = true;
        }
    }

    arch_irq_restore(key);

    if (switch_required)
        eas_sched_yield();

    return 0;
}
