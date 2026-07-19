/*
 * Copyright (c) 2026 eastra contributors
 */

/**
 * @file
 * @brief Kernel init internal interface (kernel-private)
 *
 * Scheduler internals (ready queue, pick_next) live in ksched.h.
 * Architecture porting interface lives in <eas/arch.h>.
 */

#ifndef EAS_KERNEL_KTHREAD_H
#define EAS_KERNEL_KTHREAD_H

#include <eas/thread.h>

/* ---- Kernel init --------------------------------------------------------*/

/**
 * @brief Initialize kernel data structures.
 *
 * Calls per-subsystem init (e.g. ksched_init) and prepares the
 * scheduler for thread creation.  Called from arch boot code before
 * any thread is created.
 */
void eas_kernel_init(void);

/**
 * @brief Enter the scheduler and start the first thread.
 *
 * Picks the highest-priority ready thread and performs the first
 * context switch via @ref arch_start_first_thread.  Never returns on
 * a real arch port.
 */
void eas_kernel_start(void);

#endif /* EAS_KERNEL_KTHREAD_H */
