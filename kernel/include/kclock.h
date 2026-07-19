/*
 * Copyright (c) 2026 eastra contributors
 */

/**
 * @file
 * @brief Clock internals (kernel-private)
 *
 * The monotonic tick counter is updated by the board's timer ISR via
 * eas_tick_inc().  Public access goes through eas_tick_get() declared
 * in <eas/clock.h>.
 */

#ifndef EAS_KERNEL_KCLOCK_H
#define EAS_KERNEL_KCLOCK_H

#include <eas/clock.h>

/**
 * @brief Advance the tick counter by @p ticks.
 *
 * Called from the architecture/board timer interrupt handler.  Safe to
 * call from ISR context.
 *
 * @param ticks  Number of elapsed ticks (usually 1).
 */
void eas_tick_inc(eas_tick_t ticks);

#endif /* EAS_KERNEL_KCLOCK_H */
