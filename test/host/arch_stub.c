/*
 * Copyright (c) 2026 eastra contributors
 */

#include <stdbool.h>

#include <eas/arch.h>
#include <eas/thread.h>
#include <ksched.h>

/*
 * Host-side ISR state, controllable by tests via eas_host_set_isr().
 * The real target port reads a hardware nesting counter; on the host
 * we just flip this bool.
 */
static bool g_host_in_isr;

void eas_host_set_isr(bool in_isr)
{
    g_host_in_isr = in_isr;
}

void arch_syscall_yield(void)
{
    ksched_resched();
    if (g_switch_target != NULL) {
        g_current_thread = g_switch_target;
        g_switch_target = NULL;
    }
}

void arch_syscall_start(struct eas_thread *thread)
{
    g_current_thread = thread;
}

void arch_stack_init(struct eas_thread *thread,
                     void (*entry)(void *arg),
                     void *arg)
{
    (void)entry;
    (void)arg;
    eas_thread_sp_set(thread, (char *)thread->stack_base + thread->stack_size);
}

unsigned int arch_irq_lock(void)
{
    return 0;
}

void arch_irq_restore(unsigned int key)
{
    (void)key;
}

bool arch_irq_enabled(void)
{
    return true;
}

void arch_cpu_idle(void)
{
}

bool arch_in_isr(void)
{
    return g_host_in_isr;
}

void arch_timer_init(void)
{
    /* Host stub: no hardware timer to program. */
}

void arch_timer_rearm(void)
{
    /* Host stub: nothing to rearm. */
}
