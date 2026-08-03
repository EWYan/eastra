/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief Kernel initialization
 *
 * Entry point for the C-level kernel startup.  Called from the arch
 * boot code after memory and the stack are set up.
 */

#include <eas/config.h>
#include <eas/thread.h>
#include <eas/arch.h>
#include "kthread.h"
#include "ksched.h"
#include "kclock.h"
#include "ktimer.h"

/* ---- Init ---------------------------------------------------------------*/

void eas_kernel_init(void)
{
    ktimer_init();
    ksched_init();
    kclock_init();
}

void eas_kernel_start(void)
{
    struct eas_thread *first = ksched_pick_next();
    if (first == NULL)
        return;

    arch_syscall_start(first);
}
