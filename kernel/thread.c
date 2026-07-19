/*
 * Copyright (c) 2026 eastra contributors
 */

/**
 * @file
 * @brief Minimal thread implementation
 *
 * Cooperative priority scheduler with a single global ready queue.
 * Context switching and stack setup are delegated to the arch layer
 * (see <eas/arch.h>); the weak default stubs do no real register
 * work, so this code is testable on a host without arch support.
 */

#include <eas/config.h>
#include <eas/thread.h>
#include <eas/heap.h>
#include <eas/arch.h>
#include <string.h>
#include "eas/clock.h"
#include "include/kthread.h"
#include "include/ksched.h"

/* ---- Arch stubs (overridden by a real arch port) ------------------------*/

__attribute__((weak))
void arch_syscall_yield(void)
{
    /* Host stub: no real trap, so do the scheduling decision inline
     * and "switch" by just updating g_current_thread. */
    ksched_do_yield();
    if (g_switch_target != NULL) {
        g_current_thread = g_switch_target;
        g_switch_target = NULL;
    }
}

__attribute__((weak))
void arch_syscall_start(struct eas_thread *thread)
{
    /* Host stub: no real trap; just become the thread. */
    g_current_thread = thread;
}

__attribute__((weak))
void arch_stack_init(struct eas_thread *thread,
                         void (*entry)(void *arg),
                         void *arg)
{
    /* Host stub: no register frame to build; just record the initial
     * stack pointer (top of the stack region) so the thread is
     * switchable by the host stub. */
    (void)entry;
    (void)arg;
    eas_thread_sp_set(thread, (char *)thread->stack_base + thread->stack_size);
}

__attribute__((weak))
unsigned int arch_irq_lock(void)
{
    /* Host stub: no real interrupt masking. */
    return 0;
}

__attribute__((weak))
void arch_irq_restore(unsigned int key)
{
    (void)key;
}

__attribute__((weak))
bool arch_irq_enabled(void)
{
    return true;
}

__attribute__((weak))
void arch_cpu_idle(void)
{
    /* Host stub: nothing to wait for. */
}

__attribute__((weak))
bool arch_in_isr(void)
{
    /* Host stub: no trap entry exists. */
    return false;
}

/* ---- Public API ---------------------------------------------------------*/

struct eas_thread *eas_thread_create(struct eas_thread *storage,
                                     const char *name,
                                     int priority,
                                     void *stack,
                                     size_t stack_size,
                                     eas_thread_entry_t entry,
                                     void *arg)
{
    struct eas_thread *t;

    if (entry == NULL || stack_size == 0)
        return NULL;

    /* Allocate thread object if not provided. */
    if (storage != NULL) {
        t = storage;
    } else {
        t = eas_heap_malloc(NULL, sizeof(*t));
        if (t == NULL)
            return NULL;
    }

    /* Allocate stack if not provided. */
    if (stack == NULL) {
        stack = eas_heap_malloc(NULL, stack_size);
        if (stack == NULL) {
            if (storage == NULL)
                eas_heap_free(NULL, t);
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
    t->state_node     = (struct eas_list_node)EAS_LIST_NODE_INIT(t->state_node);

    if (name != NULL) {
        strncpy(t->name, name, CONFIG_EAS_THREAD_NAME_SIZE);
        t->name[CONFIG_EAS_THREAD_NAME_SIZE] = '\0';
    } else {
        t->name[0] = '\0';
    }

    /* Build the initial stack frame (arch-specific). */
    arch_stack_init(t, entry, arg);

    ksched_add_to_ready(t);
    return t;
}

void eas_thread_yield(void)
{
    if (arch_in_isr())
        ksched_do_yield();
    else
        arch_syscall_yield();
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
    strncpy(thread->name, name, CONFIG_EAS_THREAD_NAME_SIZE);
    thread->name[CONFIG_EAS_THREAD_NAME_SIZE] = '\0';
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
        eas_thread_yield();
        return;
    }

    unsigned int key = arch_irq_lock();
    struct eas_thread *current = g_current_thread;

    ksched_remove_from_ready(current);
    current->expire_ticks = eas_tick_get() + duration;
    ksched_add_to_delay(current);
    arch_syscall_yield();
    arch_irq_restore(key);
}
