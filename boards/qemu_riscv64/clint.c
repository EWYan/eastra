/*
 * Copyright (c) 2026 eastra contributors
 */

/**
 * @file
 * @brief QEMU virt CLINT timer driver
 *
 * Programs the per-hart mtimecmp comparator from the CLINT's free-running
 * @c mtime counter.  The board's timer ISR calls eas_timer_rearm()
 * to rearm the next deadline; this file supplies that override of the
 * kernel's weak default.
 */

#include "include/clint.h"
#include "include/sys_io.h"
#include "include/riscv_csr.h"
#include "include/riscv_encoding.h"

/* The kernel clock ISR calls eas_timer_rearm() after eas_tick_inc().
 * Supply the board's implementation here so the weak default in
 * kernel/clock.c is overridden. */
#include "../../../kernel/include/kclock.h"

uint64_t clint_mtime_get(void)
{
    return sys_read64(QEMU_RISCV_CLINT_MTIME);
}

void clint_timer_schedule(uint64_t interval)
{
    unsigned long hart = r_mhartid();
    uint64_t now = clint_mtime_get();
    sys_write64(QEMU_RISCV_CLINT_MTIMECMP(hart), now + interval);
}

void clint_timer_enable(void)
{
    EAS_CSR_SET(mie, MIE_MTIE);
}

void clint_timer_disable(void)
{
    EAS_CSR_CLEAR(mie, MIE_MTIE);
}

/**
 * @brief Rearm the hardware timer for the next kernel tick.
 *
 * Called from the kernel clock ISR (clock_tick_handler in
 * kernel/clock.c) after the tick counter is advanced.  Programs the
 * next mtimecmp deadline.
 */
void eas_timer_rearm(void)
{
    clint_timer_schedule(QEMU_RISCV_TIMER_INTERVAL);
}
