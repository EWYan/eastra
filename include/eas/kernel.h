/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief Kernel public entry point
 *
 * Startup interface for board boot code and applications.  The arch
 * boot sequence calls eas_kernel_init() to bring up scheduler/clock
 * data structures, then creates the initial threads and calls
 * eas_kernel_start() to enter the scheduler (never returns on a real
 * arch port).
 *
 * Per-subsystem public APIs (threads, synchronization, timers) live
 * in their own headers under <eas/...>; include the ones you need.
 */

#ifndef EAS_KERNEL_H
#define EAS_KERNEL_H

#include <eas/thread.h>

#ifdef __cplusplus
extern "C" {
#endif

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
 * context switch via @ref arch_syscall_start.  Never returns on
 * a real arch port.
 */
void eas_kernel_start(void);

#ifdef __cplusplus
}
#endif

#endif /* EAS_KERNEL_H */
