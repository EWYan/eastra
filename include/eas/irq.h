/*
 * Copyright (c) 2026 eastra contributors
 */

/**
 * @file
 * @brief Kernel interrupt dispatch interface
 *
 * A single flat IRQ number space managed by the kernel.  Each arch port
 * maps its hardware interrupt sources (timer, software, external, etc.)
 * into this space via constants defined in <eas/arch_irq.h>.  Drivers
 * and kernel subsystems register handlers with eas_irq_register(); the
 * arch trap entry calls eas_irq_dispatch() for every interrupt.
 *
 * The table is statically allocated and indexed by IRQ number, so
 * dispatch is O(1).  Unregistered IRQs are silently ignored (optionally
 * logged in debug builds).
 *
 * IRQ number allocation:
 *
 *   0 .. EAS_IRQ_ARCH_BASE-1            reserved / kernel-internal
 *   EAS_IRQ_ARCH_BASE .. EAS_NR_IRQS-1  arch-defined (timer, ext, PLIC, ...)
 *
 * The arch layer's <eas/arch_irq.h> defines EAS_IRQ_ARCH_BASE and the
 * individual IRQ source numbers within the arch range.
 */

#ifndef EAS_IRQ_H
#define EAS_IRQ_H

#include <stdint.h>
#include <stdbool.h>
#include <eas/config.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Default total number of IRQ slots in the dispatch table.  An arch or
 * board may override this via Kconfig / -D if it needs more.
 */
#ifndef CONFIG_EAS_NR_IRQS
#define CONFIG_EAS_NR_IRQS  64
#endif

/** Total number of IRQ slots. */
#define EAS_NR_IRQS  CONFIG_EAS_NR_IRQS

/**
 * @brief Interrupt service routine signature.
 *
 * @param irq  The IRQ number that fired.
 * @param arg  User-provided argument registered with the handler.
 */
typedef void (*eas_irq_handler_t)(int irq, void *arg);

/**
 * @brief Register a handler for IRQ @p irq.
 *
 * If a handler was already registered for @p irq it is replaced.
 * Passing @c NULL detaches any existing handler.
 *
 * @param irq     IRQ number to register for.
 * @param handler ISR function, or NULL to detach.
 * @param arg     Opaque argument passed to the handler when invoked.
 *
 * @return 0 on success, -EINVAL if @p irq is out of range.
 */
int eas_irq_register(int irq, eas_irq_handler_t handler, void *arg);

/**
 * @brief Detach the handler for IRQ @p irq.
 *
 * Equivalent to eas_irq_register(irq, NULL, NULL).
 *
 * @return 0 on success, -EINVAL if @p irq is out of range.
 */
int eas_irq_detach(int irq);

/**
 * @brief Dispatch an interrupt to its registered handler.
 *
 * Called by the architecture trap entry for every interrupt.  If no
 * handler is registered for @p irq the call is a no-op.
 *
 * @param irq  IRQ number to dispatch.
 */
void eas_irq_dispatch(int irq);

/**
 * @brief Check whether a handler is registered for @p irq.
 *
 * @return true if a handler is registered, false otherwise.
 */
bool eas_irq_is_registered(int irq);

#ifdef __cplusplus
}
#endif

#endif /* EAS_IRQ_H */
