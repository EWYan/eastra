/*
 * Copyright (c) 2026 eastra contributors
 */

/**
 * @file
 * @brief Kernel initialization
 *
 * Entry point for the C-level kernel startup.  Called from the arch
 * boot code after memory and the stack are set up.
 */

#include <eas/thread.h>
#include <eas/list.h>
#include <eas/arch.h>
#include "include/kthread.h"
#include "include/ksched.h"
#include "include/kclock.h"

/* ---- Init ---------------------------------------------------------------*/

void eas_kernel_init(void)
{
    ksched_init();
    eas_clock_init();
}

void eas_kernel_start(void)
{
    struct eas_thread *first = ksched_pick_next();
    if (first == NULL)
        return;

    arch_start_first_thread(first);
}
