/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */
#ifndef EAS_KERNEL_KTIMER_H
#define EAS_KERNEL_KTIMER_H

#include <eas/timer.h>

/**
 * @brief Initialize the kernel timer subsystem.
 *
 * Initializes the global timer list.  Must be called before any
 * eas_timer_start(); in particular before ksched_init(), which starts
 * the scheduler tick timer.  Called from eas_kernel_init().
 */
void ktimer_init(void);

void ktimer_process(eas_tick_t ticks);

#endif /* EAS_KERNEL_KTIMER_H */
