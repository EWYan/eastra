/*
 * Copyright (c) 2026 eastra contributors
 */

/**
 * @file
 * @brief QEMU virt trap dispatcher
 *
 * Entered from g_trap_vector with the caller-saved registers already
 * spilled.  Reads mcause to distinguish interrupts from exceptions:
 *
 *   - timer interrupt (IRQ 7): advance the kernel tick, rearm the timer.
 *   - external interrupt (IRQ 11): dispatch via the PLIC.
 *   - any exception: print a diagnostic and park.
 */

#include "include/board.h"
#include "include/console.h"
#include "include/sys_io.h"
#include "include/riscv_csr.h"
#include "include/riscv_encoding.h"

#include <eas/arch.h>
#include <eas/clock.h>
#include "../../kernel/include/kclock.h"

/* Forward decls from the board. */
extern void plic_dispatch(void);
extern void clint_timer_schedule(uint64_t interval);

static const char *cause_name(unsigned long cause)
{
    switch (cause) {
    case CAUSE_MISALIGNED_FETCH:  return "misaligned fetch";
    case CAUSE_FETCH_ACCESS:      return "fetch access";
    case CAUSE_ILLEGAL_INSTRUCTION:return "illegal instruction";
    case CAUSE_BREAKPOINT:        return "breakpoint";
    case CAUSE_MISALIGNED_LOAD:   return "misaligned load";
    case CAUSE_LOAD_ACCESS:       return "load access";
    case CAUSE_MISALIGNED_STORE:  return "misaligned store";
    case CAUSE_STORE_ACCESS:      return "store access";
    case CAUSE_USER_ECALL:        return "user ecall";
    case CAUSE_SUPERVISOR_ECALL:  return "supervisor ecall";
    case CAUSE_MACHINE_ECALL:     return "machine ecall";
    default:                      return "unknown";
    }
}

void qemu_trap_handler(void)
{
    unsigned long mcause = r_mcause();
    unsigned long code = mcause & MCAUSE_CODE_MASK;

    if (mcause & MCAUSE_IRQ_BIT) {
        /* Interrupt. */
        switch (code) {
        case IRQ_M_TIMER:
            eas_tick_inc(1);
            clint_timer_schedule(QEMU_RISCV_TIMER_INTERVAL);
            break;
        case IRQ_M_EXTERNAL:
            plic_dispatch();
            break;
        case IRQ_M_SOFTWARE:
            /* Clear the software-interrupt pending bit (CLINT MSIP). */
            sys_write32(QEMU_RISCV_CLINT_BASE + 0UL, 0);
            break;
        default:
            console_puts("unhandled interrupt: 0x");
            /* small hex print of code */
            for (int i = 60; i >= 0; i -= 4) {
                unsigned long d = (code >> i) & 0xF;
                char c = (d < 10) ? ('0' + d) : ('a' + d - 10);
                console_putc(c);
            }
            console_putc('\n');
            break;
        }
        return;
    }

    /* Exception. */
    console_puts("exception: ");
    console_puts(cause_name(code));
    console_puts(" @ pc=0x");
    {
        unsigned long pc = r_mepc();
        for (int i = 60; i >= 0; i -= 4) {
            unsigned long d = (pc >> i) & 0xF;
            char c = (d < 10) ? ('0' + d) : ('a' + d - 10);
            console_putc(c);
        }
    }
    console_putc('\n');

    for (;;)
        arch_cpu_idle();
}
