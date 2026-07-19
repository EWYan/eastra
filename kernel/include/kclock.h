/*
 * Copyright (c) 2026 eastra contributors
 */

/**
 * @file
 * @brief Clock internals (kernel-private)
 *
 * The monotonic tick counter is updated by the kernel's own timer IRQ
 * handler, registered in eas_clock_init().  The handler calls
 * eas_tick_inc() and then eas_timer_rearm() (supplied by the board
 * timer driver) to schedule the next deadline.
 *
 * EAS_CLOCK_IRQ is the IRQ number the clock subsystem registers
 * against; it is defined by the architecture in <eas/arch_irq.h>
 * (included via the build's arch include path).
 */

#ifndef EAS_KERNEL_KCLOCK_H
#define EAS_KERNEL_KCLOCK_H

#include <eas/clock.h>
#include <eas/irq.h>
#include <eas/arch_irq.h>

/**
 * @brief Advance the tick counter by @p ticks.
 *
 * Called from the kernel clock ISR.  Safe to call from ISR context.
 *
 * @param ticks  Number of elapsed ticks (usually 1).
 */
void eas_tick_inc(eas_tick_t ticks);

/**
 * @brief Initialize the kernel clock subsystem.
 *
 * Registers the tick handler for EAS_CLOCK_IRQ.  Called from
 * eas_kernel_init().  The board timer driver must separately program
 * the initial deadline and enable the hardware interrupt.
 */
void eas_clock_init(void);

/**
 * @brief Rearm the hardware timer for the next tick.
 *
 * Implemented by the board's timer driver; the kernel clock ISR calls
 * this after advancing the tick counter.  The weak default is a no-op
 * for host builds.
 */
void eas_timer_rearm(void);

#endif /* EAS_KERNEL_KCLOCK_H */
