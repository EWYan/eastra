/*
 * Copyright (c) 2026 eastra contributors
 */

/**
 * @file
 * @brief RISC-V64 thread stack initialization
 *
 * Builds the initial saved frame for a new thread so that the first
 * arch_switch_context() (via arch_start_first_thread) "returns" into
 * the entry trampoline, which in turn calls the real thread entry.
 *
 * Only callee-saved registers (ra + s0-s11) are part of the regular
 * switch frame; on the initial frame we additionally push the entry
 * function pointer (a0) and the user argument (a1) just below the
 * callee block (see riscv_context.h).  The other registers are zeroed
 * for debuggability.
 */

#include <eas/thread.h>
#include <eas/arch.h>
#include "include/riscv_context.h"
#include "include/riscv_csr.h"
#include "include/riscv_encoding.h"

/* The saved stack frame uses unsigned long (8 bytes on RV64). */
typedef unsigned long reg_t;

/**
 * @brief Entry trampoline reached by the first context restore.
 *
 * The initial frame's @c ra points here; the entry function pointer
 * (a0) and user argument (a1) were placed on the initial frame by
 * arch_stack_init() and restored by arch_start_first_thread().  We
 * forward to the real entry and loop if it ever returns.
 *
 * Marked naked because we enter with a deliberately minimal register
 * state (no caller-pushed ra beyond the one we just popped); the body
 * is simple enough that no compiler-generated prologue is wanted.
 *
 * @param entry  Thread entry function (a0).
 * @param arg    User argument (a1).
 */
__attribute__((naked))
void riscv_thread_entry_trampoline(void)
{
    __asm__ volatile (
        "mv     a0, s1          \n"   /* a0 = user arg (s1)            */
        "jalr   s0              \n"   /* call entry (s0)               */
        "1:  wfi                \n"   /* entry returned: idle forever  */
        "    j    1b            \n"
    );
}

/* arch_stack_init is declared in <eas/arch.h>.  It must write back the
 * initial sp via eas_thread_sp_set(). */
void arch_stack_init(struct eas_thread *thread,
                     void (*entry)(void *arg),
                     void *arg)
{
    /* Top of the stack region (full-descending). */
    reg_t *sp = (reg_t *)((char *)thread->stack_base + thread->stack_size);

    /* 16-byte stack alignment per the RV64 LP64D ABI. */
    sp = (reg_t *)((uintptr_t)sp & ~(uintptr_t)0xF);

    /* The initial frame is just the callee-saved block: ra + s0-s11.
     * arch_switch_context restores these on every switch, so placing
     * the entry pointer in s0 and the argument in s1 means the
     * trampoline can find them without any special-case restore. */
    sp -= EAS_RV_CS_SIZE / sizeof(reg_t);

    /* Zero-fill the callee-saved slots for debuggability. */
    for (int i = 0; i < EAS_RV_NCALLEE; i++)
        sp[i] = 0;

    sp[EAS_RV_CS_RA / sizeof(reg_t)] = (reg_t)(void *)riscv_thread_entry_trampoline;
    sp[EAS_RV_CS_S0 / sizeof(reg_t)] = (reg_t)(void *)entry;
    sp[EAS_RV_CS_S1 / sizeof(reg_t)] = (reg_t)(void *)arg;

    eas_thread_sp_set(thread, sp);
}
