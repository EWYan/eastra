/*
 * Copyright (c) 2026 eastra contributors
 */

/**
 * @file
 * @brief QEMU virt trap dispatcher
 *
 * Entered from g_trap_vector with the caller-saved registers already
 * spilled.  Reads mcause to distinguish interrupts from exceptions.
 *
 * Interrupts are translated to kernel IRQ numbers (see
 * <riscv_irq.h>) and dispatched via eas_irq_dispatch(), which routes
 * them to whatever handler a driver or kernel subsystem registered
 * with eas_irq_register().  This keeps the board trap entry agnostic
 * of who actually handles the timer tick, UART, etc.
 *
 * Exceptions print a diagnostic and park.
 */

#include "include/board.h"
#include "include/console.h"
#include "include/sys_io.h"
#include "include/riscv_csr.h"
#include "include/riscv_encoding.h"
#include "include/riscv_irq.h"

#include <eas/arch.h>
#include <eas/irq.h>

/* Forward decl: the PLIC driver claims the pending external source and
 * dispatches it through eas_irq_dispatch() for each source id. */
extern void plic_dispatch(void);

/**
 * @brief Map a machine interrupt cause code to a kernel IRQ number.
 *
 * @return IRQ number, or -1 if the cause is not a recognized local
 *         interrupt (external interrupts are handled separately via
 *         the PLIC).
 */
static int mcause_to_irq(unsigned long code)
{
    switch (code) {
    case IRQ_M_SOFTWARE:  return EAS_IRQ_RISCV_M_SOFTWARE;
    case IRQ_M_TIMER:     return EAS_IRQ_RISCV_M_TIMER;
    case IRQ_M_EXTERNAL:  return EAS_IRQ_RISCV_M_EXTERNAL;
    default:              return -1;
    }
}

static const char *cause_name(unsigned long cause)
{
    switch (cause) {
    case CAUSE_MISALIGNED_FETCH:   return "misaligned fetch";
    case CAUSE_FETCH_ACCESS:       return "fetch access";
    case CAUSE_ILLEGAL_INSTRUCTION:return "illegal instruction";
    case CAUSE_BREAKPOINT:         return "breakpoint";
    case CAUSE_MISALIGNED_LOAD:    return "misaligned load";
    case CAUSE_LOAD_ACCESS:        return "load access";
    case CAUSE_MISALIGNED_STORE:   return "misaligned store";
    case CAUSE_STORE_ACCESS:       return "store access";
    case CAUSE_USER_ECALL:         return "user ecall";
    case CAUSE_SUPERVISOR_ECALL:   return "supervisor ecall";
    case CAUSE_MACHINE_ECALL:      return "machine ecall";
    default:                       return "unknown";
    }
}

static void print_hex(unsigned long val)
{
    console_puts("0x");
    for (int i = 60; i >= 0; i -= 4) {
        unsigned long d = (val >> i) & 0xF;
        console_putc((d < 10) ? ('0' + d) : ('a' + d - 10));
    }
}

void qemu_trap_handler(void)
{
    unsigned long mcause = r_mcause();
    unsigned long code = mcause & MCAUSE_CODE_MASK;

    if (mcause & MCAUSE_IRQ_BIT) {
        /* Interrupt.  Local interrupts (timer/software) go straight to
         * eas_irq_dispatch(); external interrupts are expanded by the
         * PLIC driver into per-source dispatches. */
        if (code == IRQ_M_EXTERNAL) {
            plic_dispatch();
        } else {
            int irq = mcause_to_irq(code);
            if (irq >= 0)
                eas_irq_dispatch(irq);
            else {
                console_puts("unhandled interrupt: ");
                print_hex(code);
                console_putc('\n');
            }
        }
        return;
    }

    /* Exception. */
    console_puts("exception: ");
    console_puts(cause_name(code));
    console_puts(" @ pc=");
    print_hex(r_mepc());
    console_putc('\n');

    for (;;)
        arch_cpu_idle();
}
