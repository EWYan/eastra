/*
 * Copyright (c) 2026 eastra contributors
 */

/**
 * @file
 * @brief RISC-V64 context switch
 *
 * arch_switch_context(next):
 *   Saves the current thread's callee-saved registers (ra, s0-s11) onto
 *   the current stack, records the resulting sp into the current
 *   thread's @c sp field, loads @p next->sp, restores its callee-saved
 *   registers and returns -- which now returns into @p next's caller.
 *
 * Because switching happens only at explicit yield points (the kernel
 * is cooperative), caller-saved temporaries need not be spilled: the
 * C ABI already makes them dead across the arch_switch_context() call.
 *
 * arch_start_first_thread(thread):
 *   Loads @p thread->sp and restores its registers.  The initial frame
 *   (see thread.c) has ra = trampoline, a0 = user arg, so the @c ret
 *   falls into the trampoline which calls the real entry.
 *
 * The @c next / @p thread argument arrives in a0.  g_current_thread
 * is updated by the C-side wrapper (eas_thread_yield) before we are
 * called, so the asm here only does the register save/restore.
 */

#include "riscv_context.h"

    .text

    .global arch_switch_context
    .type   arch_switch_context, @function
arch_switch_context:
    /* a0 = next (struct eas_thread *) */
    /* Spill callee-saved regs onto the current stack. */
    addi    sp, sp, -EAS_RV_CS_SIZE

    sd      ra,  EAS_RV_CS_RA(sp)
    sd      s0,  EAS_RV_CS_S0(sp)
    sd      s1,  EAS_RV_CS_S1(sp)
    sd      s2,  EAS_RV_CS_S2(sp)
    sd      s3,  EAS_RV_CS_S3(sp)
    sd      s4,  EAS_RV_CS_S4(sp)
    sd      s5,  EAS_RV_CS_S5(sp)
    sd      s6,  EAS_RV_CS_S6(sp)
    sd      s7,  EAS_RV_CS_S7(sp)
    sd      s8,  EAS_RV_CS_S8(sp)
    sd      s9,  EAS_RV_CS_S9(sp)
    sd      s10, EAS_RV_CS_S10(sp)
    sd      s11, EAS_RV_CS_S11(sp)

    /* Save the resulting sp into the current thread's sp field. */
    .extern g_current_thread
    la      t0, g_current_thread
    ld      t1, 0(t0)               /* t1 = g_current_thread */
    beqz    t1, 1f
    sd      sp, EAS_THREAD_SP_OFFSET(t1)   /* current_thread->sp = sp */
1:
    /* Update g_current_thread = next before restoring next's context. */
    sd      a0, 0(t0)

    /* Load the next thread's sp and restore its callee-saved regs. */
    ld      sp, EAS_THREAD_SP_OFFSET(a0)

2:
    ld      ra,  EAS_RV_CS_RA(sp)
    ld      s0,  EAS_RV_CS_S0(sp)
    ld      s1,  EAS_RV_CS_S1(sp)
    ld      s2,  EAS_RV_CS_S2(sp)
    ld      s3,  EAS_RV_CS_S3(sp)
    ld      s4,  EAS_RV_CS_S4(sp)
    ld      s5,  EAS_RV_CS_S5(sp)
    ld      s6,  EAS_RV_CS_S6(sp)
    ld      s7,  EAS_RV_CS_S7(sp)
    ld      s8,  EAS_RV_CS_S8(sp)
    ld      s9,  EAS_RV_CS_S9(sp)
    ld      s10, EAS_RV_CS_S10(sp)
    ld      s11, EAS_RV_CS_S11(sp)

    addi    sp, sp, EAS_RV_CS_SIZE
    ret
    .size   arch_switch_context, .-arch_switch_context


    .global arch_start_first_thread
    .type   arch_start_first_thread, @function
arch_start_first_thread:
    /* a0 = thread (struct eas_thread *) */
    /* Record this thread as current so later arch_switch_context()
     * saves context into the right TCB. */
    la      t0, g_current_thread
    sd      a0, 0(t0)

    ld      sp, EAS_THREAD_SP_OFFSET(a0)   /* load initial sp */

    /* Restore the initial callee-saved frame (same as a normal switch).
 */
    ld      ra,  EAS_RV_CS_RA(sp)
    ld      s0,  EAS_RV_CS_S0(sp)
    ld      s1,  EAS_RV_CS_S1(sp)
    ld      s2,  EAS_RV_CS_S2(sp)
    ld      s3,  EAS_RV_CS_S3(sp)
    ld      s4,  EAS_RV_CS_S4(sp)
    ld      s5,  EAS_RV_CS_S5(sp)
    ld      s6,  EAS_RV_CS_S6(sp)
    ld      s7,  EAS_RV_CS_S7(sp)
    ld      s8,  EAS_RV_CS_S8(sp)
    ld      s9,  EAS_RV_CS_S9(sp)
    ld      s10, EAS_RV_CS_S10(sp)
    ld      s11, EAS_RV_CS_S11(sp)

    addi    sp, sp, EAS_RV_CS_SIZE
    ret                         /* into riscv_thread_entry_trampoline */
    .size   arch_start_first_thread, .-arch_start_first_thread


    .section .note.GNU-stack,"",@progbits
