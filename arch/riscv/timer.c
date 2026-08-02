/*
 * Copyright (c) 2026 eastra contributors
 */

/**
 * @file
 * @brief RISC-V machine timer startup
 *
 * Programs the first mtimecmp deadline and enables the machine timer
 * interrupt (mie.MTIE).  Called by the board after eas_kernel_init()
 * so the kernel's tick handler is registered before the timer starts
 * firing.  The per-tick rearm lives in clint.c (eas_timer_rearm());
 * this routine only handles the one-time bring-up.
 */

#include <eas/config.h>
#include "clint.h"
#include "riscv_csr.h"
#include "riscv_encoding.h"

void arch_timer_init(void)
{
    clint_timer_schedule(CONFIG_CLINT_TIMER_INTERVAL);
    clint_timer_enable();
}
