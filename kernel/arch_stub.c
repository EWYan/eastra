/*
 * Copyright (c) 2026 eastra contributors
 */

#include <eas/arch.h>
#include <eas/thread.h>
#include "include/ksched.h"

__attribute__((weak))
void arch_syscall_yield(void)
{
    ksched_do_yield();
    if (g_switch_target != NULL) {
        g_current_thread = g_switch_target;
        g_switch_target = NULL;
    }
}

__attribute__((weak))
void arch_syscall_start(struct eas_thread *thread)
{
    g_current_thread = thread;
}

__attribute__((weak))
void arch_stack_init(struct eas_thread *thread,
                     void (*entry)(void *arg),
                     void *arg)
{
    (void)entry;
    (void)arg;
    eas_thread_sp_set(thread, (char *)thread->stack_base + thread->stack_size);
}

__attribute__((weak))
unsigned int arch_irq_lock(void)
{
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
}

__attribute__((weak))
bool arch_in_isr(void)
{
    return false;
}
