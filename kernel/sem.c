/*
 * Copyright (c) 2026 eastra contributors
 */

#include "eas/arch.h"
#include "eas/clock.h"
#include "eas/list.h"
#include <eas/config.h>
#include <eas/semphore.h>
#include <include/ksched.h>
#include <stdbool.h>
#include <stdint.h>


int eas_sem_init(struct eas_sem *sem,
                 unsigned int initial_count,
                 unsigned int limit)
{
    eas_list_init(&sem->waiters);
    sem->count = initial_count;
    sem->limit = limit;

    return 0;
}

int eas_sem_take(struct eas_sem *sem, eas_tick_t timeout)
{
    if (arch_in_isr()) {
        return EINVAL;
    }
    bool wakeup = false;
    eas_tick_t pre_ticks = eas_tick_get();

    for (;;) {
        unsigned int key = arch_irq_lock();
        if (sem->count > 0) {
            sem->count--;
            arch_irq_restore(key);
            return 0;
        }

        if (EAS_SEM_NO_WAIT == timeout) {
            arch_irq_restore(key);
            return EINVAL;
        }

        if (wakeup && (EAS_SEM_WAIT_FOREVER != timeout)) {
            eas_tick_t delta_ticks = eas_tick_get() - pre_ticks;
            if (!CLOCK_EXPIRED(delta_ticks, timeout)) {
                arch_irq_restore(key);
                return ETIMEDOUT;
            }
            timeout = timeout - delta_ticks;
        }

        {
            eas_list_remove(&g_current_thread->state_node);
            eas_list_append(&sem->waiters, &g_current_thread->wait_node);
            if (EAS_SEM_WAIT_FOREVER != timeout) {
                ksched_add_to_delay(g_current_thread, timeout);
            }
            eas_sched_yield();
            arch_irq_restore(key);
            wakeup = true;
        }
    }
    return 0;
}

static int eas_sem_give_internal(struct eas_sem *sem, bool give_all)
{
    bool switch_required = false;
    unsigned int key = arch_irq_lock();
    struct eas_list *wait_list = &sem->waiters;
    if(sem->count == sem->limit) {
        arch_irq_restore(key);
        return EINVAL;
    } else {
        sem->count++;
        if (eas_list_is_empty(wait_list)) {
            arch_irq_restore(key);
            return 0;
        } else if (give_all) {
            struct eas_list_node *pos;
            struct eas_list_node *tmp;
            eas_list_for_each_safe(wait_list, pos, tmp) {
                struct eas_thread *thread =
                    eas_list_entry(pos, struct eas_thread, wait_node);
                eas_list_remove(&thread->wait_node);
                switch_required = ksched_wakeup(thread);
            }
         } else {
             struct eas_thread *thread =
                 eas_list_entry(eas_list_peek_head(wait_list), struct eas_thread, wait_node);
             switch_required = ksched_wakeup(thread);
         }
    }

    if (switch_required) {
        eas_sched_yield();
    }

    return 0;
}

int eas_sem_give(struct eas_sem *sem)
{
    return eas_sem_give_internal(sem, false);
}

int eas_sem_give_all(struct eas_sem *sem)
{
    return eas_sem_give_internal(sem, true);
}
