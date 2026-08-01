/*
 * Copyright (c) 2026 eastra contributors
 */

/**
 * @file
 * @brief RISC-V CLINT timer driver
 *
 * Programs the per-hart mtimecmp comparator from the CLINT's free-running
 * @c mtime counter.  The board's timer ISR calls eas_timer_rearm()
 * to rearm the next deadline; this file supplies that override of the
 * kernel's weak default.
 *
 * The CLINT's mtime and mtimecmp are always 64-bit memory-mapped
 * registers, regardless of XLEN.  On RV64 a single 64-bit load/store
 * suffices; on RV32 the 64-bit register is split into two 32-bit
 * halves and must be accessed with a rollover-safe read sequence
 * (for mtime) or a write-high-first sequence (for mtimecmp) to avoid
 * spurious interrupts and torn reads.
 */

#include <eas/config.h>
#include "include/clint.h"
#include "include/sys_io.h"
#include "include/riscv_csr.h"
#include "include/riscv_encoding.h"

/* The kernel clock ISR calls eas_timer_rearm() after eas_tick_inc().
 * Supply the board's implementation here so the weak default in
 * kernel/clock.c is overridden. */
#include "include/kclock.h"

#if RISCV_XLEN == 32

/*
 * RV32: read the 64-bit mtime counter via the standard rollover-safe
 * sequence (read lo, read hi, re-read lo; retry if lo wrapped).
 */
uint64_t clint_mtime_get(void)
{
    uintptr_t base = CLINT_MTIME;
    uint32_t hi, lo, hi2;

    do {
        hi  = sys_read32(base + 4);
        lo  = sys_read32(base);
        hi2 = sys_read32(base + 4);
    } while (hi != hi2);

    return ((uint64_t)hi << 32) | lo;
}

/*
 * RV32: write mtimecmp high word first (0xFFFFFFFF), then low word,
 * then the real high word.  Writing the high word to all-ones first
 * guarantees mtimecmp > mtime during the low-word update, preventing
 * a spurious timer interrupt.
 */
void clint_timer_schedule(uint64_t interval)
{
    unsigned long hart = r_mhartid();
    uintptr_t cmp = CLINT_MTIMECMP(hart);
    uint64_t now = clint_mtime_get();
    uint64_t deadline = now + interval;

    sys_write32(cmp + 4, 0xFFFFFFFF);
    sys_write32(cmp,     (uint32_t)deadline);
    sys_write32(cmp + 4, (uint32_t)(deadline >> 32));
}

#else /* RV64 */

uint64_t clint_mtime_get(void)
{
    return sys_read64(CLINT_MTIME);
}

void clint_timer_schedule(uint64_t interval)
{
    unsigned long hart = r_mhartid();
    uint64_t now = clint_mtime_get();
    sys_write64(CLINT_MTIMECMP(hart), now + interval);
}

#endif /* RISCV_XLEN */

void clint_timer_enable(void)
{
    RISCV_CSR_SET(mie, MIE_MTIE);
}

void clint_timer_disable(void)
{
    RISCV_CSR_CLEAR(mie, MIE_MTIE);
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
    clint_timer_schedule(CONFIG_CLINT_TIMER_INTERVAL);
}
