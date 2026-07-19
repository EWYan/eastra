/*
 * Copyright (c) 2026 eastra contributors
 */

/**
 * @file
 * @brief QEMU virt CLINT timer driver
 *
 * Programs the per-hart mtimecmp comparator from the CLINT's free-running
 * @c mtime counter.  The board's tick ISR calls clint_timer_schedule()
 * to rearm the next deadline.
 */

#include "include/clint.h"
#include "include/sys_io.h"
#include "include/riscv_csr.h"
#include "include/riscv_encoding.h"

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
