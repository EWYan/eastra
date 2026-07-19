/*
 * Copyright (c) 2026 eastra contributors
 */

/**
 * @file
 * @brief RISC-V64 interrupt masking and ISR context tracking
 *
 * arch_irq_lock() / arch_irq_restore() / arch_irq_enabled() manipulate
 * the machine-mode global interrupt enable (mstatus.MIE).  The "key"
 * returned by arch_irq_lock() is the previous mstatus so the matching
 * restore can put it back exactly -- enabling nesting and conditional
 * unmasking.
 *
 * These are not nestable by themselves: arch_irq_lock() unconditionally
 * clears MIE; arch_irq_restore(key) writes back @p key.  Callers that
 * need nesting count themselves and only call restore when the count
 * hits zero.
 *
 * arch_in_isr() queries a nesting counter that the trap vector
 * (trap_vector.S) increments on entry and decrements before mret.  Any
 * non-zero depth means we are executing inside an interrupt/exception
 * handler.
 */

#include <eas/config.h>
#include <eas/arch.h>
#include "include/riscv_csr.h"
#include "include/riscv_encoding.h"

/*
 * Trap nesting depth.  Incremented by g_trap_vector on entry,
 * decremented before mret.  Accessed from assembly so it is a plain
 * global (no static); volatile because it's modified from asm and read
 * from C.
 */
volatile unsigned int g_isr_nest_count;

unsigned int arch_irq_lock(void)
{
    unsigned long prev = r_mstatus();
    RISCV_CSR_CLEAR(mstatus, MSTATUS_MIE);
    return (unsigned int)prev;
}

void arch_irq_restore(unsigned int key)
{
    /* Restore the previous MIE state by writing the saved mstatus back.
     * Only the MIE bit is meaningful to callers; the other fields of
     * mstatus we leave untouched by OR-ing the saved MIE bit in or
     * clearing it. */
    if (key & MSTATUS_MIE)
        RISCV_CSR_SET(mstatus, MSTATUS_MIE);
    else
        RISCV_CSR_CLEAR(mstatus, MSTATUS_MIE);
}

bool arch_irq_enabled(void)
{
    return (r_mstatus() & MSTATUS_MIE) != 0;
}

bool arch_in_isr(void)
{
    return g_isr_nest_count > 0;
}
