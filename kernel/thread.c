/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief Minimal thread implementation
 *
 * Cooperative priority scheduler with a single global ready queue.
 * Context switching and stack setup are delegated to the arch layer
 * (see <eas/arch.h>).
 */

#include <eas/config.h>
#include <eas/thread.h>
#include <eas/mm.h>
#include <eas/arch.h>
#include <string.h>
#include "eas/clock.h"
#include "kthread.h"
#include "ksched.h"

/* ---- Public API ---------------------------------------------------------*/

struct eas_thread *eas_thread_create(struct eas_thread *storage, const char *name, int priority,
                                     void *stack, size_t stack_size, eas_thread_entry_t entry,
                                     void *arg)
{
    struct eas_thread *t;

    if (entry == NULL || stack_size == 0)
        return NULL;

    /* Allocate thread object if not provided.  Dynamic threads use
     * the default kernel heap (eas_malloc family); a raw heap handle
     * of NULL is an error at the eas_heap_* layer, not "default". */
    if (storage != NULL) {
        t = storage;
    } else {
        t = eas_malloc(sizeof(*t));
        if (t == NULL)
            return NULL;
    }

    /* Allocate stack if not provided. */
    if (stack == NULL) {
        stack = eas_malloc(stack_size);
        if (stack == NULL) {
            if (storage == NULL)
                eas_free(t);
            return NULL;
        }
    }

    memset(t, 0, sizeof(*t));
    t->sched_priority = (uint8_t)priority;
    t->init_priority  = (uint8_t)priority;
    t->stack_base     = stack;
    t->stack_size     = stack_size;
    t->entry          = entry;
    t->arg            = arg;

    mlist_node_init(&t->state_node);
    mlist_node_init(&t->wait_node);
    mlist_init(&t->mutex_list);

    if (name != NULL) {
        strncpy(t->name, name, CONFIG_THREAD_NAME_SIZE);
        t->name[CONFIG_THREAD_NAME_SIZE] = '\0';
    } else {
        t->name[0] = '\0';
    }

    /* Build the initial stack frame (arch-specific). */
    arch_stack_init(t, entry, arg);

    /* Preemption point: ksched_add_to_ready() returns true when the new
     * thread outranks the current one -- yield so it runs immediately.
     * Skipped during early boot (returns false when no thread is
     * running). */
    if (ksched_add_to_ready(t))
        eas_sched_yield();

    return t;
}

struct eas_thread *eas_thread_current(void)
{
    return g_current_thread;
}

int eas_thread_get_priority(struct eas_thread *thread)
{
    if (thread == NULL)
        return -1;
    return thread->sched_priority;
}

void eas_thread_set_priority(struct eas_thread *thread, int priority)
{
    if (thread == NULL)
        return;

    bool in_ready = ksched_thread_is_ready(thread);
    if (in_ready)
        ksched_remove_from_ready(thread);

    thread->sched_priority = (uint8_t)priority;

    if (in_ready)
        ksched_add_to_ready(thread);
}

void eas_thread_set_name(struct eas_thread *thread, const char *name)
{
    if (thread == NULL)
        return;
    if (name == NULL) {
        thread->name[0] = '\0';
        return;
    }
    strncpy(thread->name, name, CONFIG_THREAD_NAME_SIZE);
    thread->name[CONFIG_THREAD_NAME_SIZE] = '\0';
}

const char *eas_thread_get_name(struct eas_thread *thread)
{
    if (thread == NULL)
        return NULL;
    if (thread->name[0] == '\0')
        return NULL;
    return thread->name;
}

void *eas_thread_get_stack_base(struct eas_thread *thread)
{
    if (thread == NULL)
        return NULL;
    return thread->stack_base;
}

size_t eas_thread_get_stack_size(struct eas_thread *thread)
{
    if (thread == NULL)
        return 0;
    return thread->stack_size;
}

void *eas_thread_sp_get(const struct eas_thread *thread)
{
    if (thread == NULL)
        return NULL;
    return thread->sp;
}

void eas_thread_sp_set(struct eas_thread *thread, void *sp)
{
    if (thread == NULL)
        return;
    thread->sp = sp;
}

void eas_thread_sleep(uint32_t ms)
{
    if (arch_in_isr() || eas_sched_locked() || g_current_thread == NULL ||
        g_current_thread == g_idle_thread)
        return;

    eas_tick_t duration = EAS_MS_TO_TICKS(ms);
    if (duration == 0) {
        arch_syscall_yield();
        return;
    }

    unsigned int key           = arch_irq_lock();
    struct eas_thread *current = g_current_thread;

    ksched_remove_from_ready(current);
    ksched_add_to_delay(current, duration);
    arch_syscall_yield();
    arch_irq_restore(key);
}
