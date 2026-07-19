/*
 * Copyright (c) 2026 eastra contributors
 */

/**
 * @file
 * @brief Architecture porting interface
 *
 * Contract between the architecture-independent kernel and the
 * per-architecture port layer (under @c arch/<arch>/).  Each port
 * implements the functions declared here; the kernel provides weak
 * host stubs so the core can be compiled and tested on a host without
 * a real arch port.
 *
 * The interface is split into three groups:
 *
 *   - @ref arch_switch_context  : switch CPU context to a thread
 *   - @ref arch_stack_init      : build the initial stack frame
 *   - @ref arch_irq_*           : interrupt / critical-section control
 *
 * Naming convention: arch-port symbols use the @c arch_ prefix, kept
 * short since the @c eas_ project prefix is already carried by the
 * header path (<eas/arch.h>) and the surrounding @c eas_thread_* /
 * @c eas_sched_* public APIs.
 */

#ifndef EAS_ARCH_H
#define EAS_ARCH_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <eas/config.h>

#ifdef __cplusplus
extern "C" {
#endif

struct eas_thread;

/* ---- Context switching --------------------------------------------------*/

/**
 * @brief Switch to @p next thread.
 *
 * Saves the current thread's CPU context and resumes @p next.  The
 * "current" thread is whichever the arch layer last switched to; the
 * kernel tracks it via @ref g_current_thread.
 *
 * Implemented by the architecture layer.  The kernel provides a weak
 * default that only updates @ref g_current_thread (no real register
 * save/restore), so the core is testable on a host.
 *
 * @param next  Thread to switch to.
 */
void arch_switch_context(struct eas_thread *next);

/* ---- Stack initialization -----------------------------------------------*/

/**
 * @brief Build the initial stack frame for a new thread.
 *
 * Sets up the stack so that when the scheduler first switches to
 * @p thread, the CPU "returns" into @p entry with argument @p arg.
 * The exact layout (PC, SP, callee-saved registers, PSW, etc.) is
 * arch-specific.
 *
 * @param thread     Thread being created (used to read stack_base/
 *                   stack_size and to write back the initial stack
 *                   pointer via @ref eas_thread_sp_set).
 * @param entry      Thread entry function.
 * @param arg        Argument passed to @p entry.
 *
 * The arch layer is expected to populate the thread's saved stack
 * pointer itself by calling @ref eas_thread_sp_set.
 */
void arch_stack_init(struct eas_thread *thread,
                         void (*entry)(void *arg),
                         void *arg);

/* ---- Interrupt / critical-section control -------------------------------*/

/**
 * @brief Disable all maskable interrupts on the current CPU.
 *
 * @return An opaque "key" representing the previous interrupt state,
 *         to be passed to @ref arch_irq_restore.  May be a no-op
 *         on architectures without interrupt masking (e.g. host).
 */
unsigned int arch_irq_lock(void);

/**
 * @brief Restore the interrupt state saved by @ref arch_irq_lock.
 *
 * @param key  Value returned by the matching arch_irq_lock().
 */
void arch_irq_restore(unsigned int key);

/**
 * @brief Query whether interrupts are currently enabled.
 *
 * @return true if interrupts are enabled, false if masked.
 */
bool arch_irq_enabled(void);

/* ---- Thread startup / idle ------------------------------------------------*/

/**
 * @brief Start the first thread.
 *
 * Called once after eas_kernel_init() to enter the scheduler.  Performs
 * the first context switch to @p thread without saving any prior context
 * (there is no "previous" thread).  The arch layer must never return.
 *
 * The kernel provides a weak default that simply updates
 * @ref g_current_thread so host tests can drive the scheduler.
 *
 * @param thread  First thread to run (never NULL).
 */
void arch_start_first_thread(struct eas_thread *thread);

/**
 * @brief Enter architecture low-power wait state.
 *
 * Called by the idle thread when there is no ready work.  A real port
 * typically executes @c wfi (RISC-V) or @c wfe (ARM) so the CPU halts
 * until the next interrupt.  The weak host default is a no-op.
 */
void arch_cpu_idle(void);

/**
 * @brief Query whether the current context is an interrupt context.
 *
 * Returns true when called from code running inside a trap/interrupt
 * handler (i.e. between the trap entry and the matching mret/iret).
 * The arch port maintains a nesting counter so nested interrupts are
 * accounted for; any non-zero depth means we are in ISR context.
 *
 * The weak host default returns false since host tests have no real
 * trap entry.
 *
 * @return true if executing in interrupt context, false otherwise.
 */
bool arch_in_isr(void);

#ifdef __cplusplus
}
#endif

#endif /* EAS_ARCH_H */
