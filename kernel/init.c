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
#include "include/kthread.h"
#include "include/ksched.h"

/* ---- Init ---------------------------------------------------------------*/

void eas_kernel_init(void)
{
    ksched_init();
}
