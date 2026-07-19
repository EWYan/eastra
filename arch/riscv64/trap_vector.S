/*
 * Copyright (c) 2026 eastra contributors
 */

/**
 * @file
 * @brief QEMU virt trap vector
 *
 * The machine trap vector (mtvec).  On entry the hardware has not saved
 * any general-purpose registers, so we spill the full register set
 * (caller-saved + callee-saved + mepc + mstatus) onto the current
 * stack as a trap frame, call the C dispatcher, and restore + mret.
 *
 * Saving the full set (not just caller-saved) is required because a
 * trap may trigger a context switch (via the EAS_SYS_YIELD /
 * EAS_SYS_START syscalls): the switch exchanges @c sp, so the restore
 * path must be able to recover every register from the frame of
 * whichever thread we switch to.
 *
 * The C handler may request a context switch by setting the global
 * @c g_switch_target to the next thread (NULL means "stay on the
 * current thread").  If set, we store the current sp into
 * current->sp and load sp from switch_target->sp before restoring.
 */

#include "include/riscv_encoding.h"
#include "include/riscv_context.h"

    .extern g_isr_nest_count
    .extern g_current_thread
    .extern g_switch_target

    .text
    .align 2
    .global g_trap_vector
    .type   g_trap_vector, @function

g_trap_vector:
    /* Build the trap frame on the current stack. */
    addi    sp, sp, -EAS_RV_TF_SIZE

    /* Caller-saved registers (ra + t0-t6 + a0-a7). */
    sd      ra,  EAS_RV_TF_RA(sp)
    sd      t0,  EAS_RV_TF_T0(sp)
    sd      t1,  EAS_RV_TF_T1(sp)
    sd      t2,  EAS_RV_TF_T2(sp)
    sd      t3,  EAS_RV_TF_T3(sp)
    sd      t4,  EAS_RV_TF_T4(sp)
    sd      t5,  EAS_RV_TF_T5(sp)
    sd      t6,  EAS_RV_TF_T6(sp)
    sd      a0,  EAS_RV_TF_A0(sp)
    sd      a1,  EAS_RV_TF_A1(sp)
    sd      a2,  EAS_RV_TF_A2(sp)
    sd      a3,  EAS_RV_TF_A3(sp)
    sd      a4,  EAS_RV_TF_A4(sp)
    sd      a5,  EAS_RV_TF_A5(sp)
    sd      a6,  EAS_RV_TF_A6(sp)
    sd      a7,  EAS_RV_TF_A7(sp)

    /* Callee-saved registers (s0-s11). */
    sd      s0,  EAS_RV_TF_S0(sp)
    sd      s1,  EAS_RV_TF_S1(sp)
    sd      s2,  EAS_RV_TF_S2(sp)
    sd      s3,  EAS_RV_TF_S3(sp)
    sd      s4,  EAS_RV_TF_S4(sp)
    sd      s5,  EAS_RV_TF_S5(sp)
    sd      s6,  EAS_RV_TF_S6(sp)
    sd      s7,  EAS_RV_TF_S7(sp)
    sd      s8,  EAS_RV_TF_S8(sp)
    sd      s9,  EAS_RV_TF_S9(sp)
    sd      s10, EAS_RV_TF_S10(sp)
    sd      s11, EAS_RV_TF_S11(sp)

    /* Save mepc and mstatus into the frame so a context switch can
     * restore them from the next thread's frame.  The handler may
     * also modify mepc in the frame (e.g. ecall advances it past the
     * ecall instruction). */
    csrr    t0, mepc
    csrr    t1, mstatus
    sd      t0, EAS_RV_TF_MEPC(sp)
    sd      t1, EAS_RV_TF_MSTATUS(sp)

    /* Increment the ISR nesting depth so arch_in_isr() returns true. */
    la      t0, g_isr_nest_count
    lw      t1, 0(t0)
    addi    t1, t1, 1
    sw      t1, 0(t0)

    /* Pass the frame pointer (sp) to the C handler so it can modify
     * saved mepc/mstatus in place. */
    mv      a0, sp
    call    qemu_trap_handler

    /* Decrement the ISR nesting depth before returning. */
    la      t0, g_isr_nest_count
    lw      t1, 0(t0)
    addi    t1, t1, -1
    sw      t1, 0(t0)

    /* If the handler requested a context switch, g_switch_target is
     * non-NULL.  Save the current sp into g_current_thread->sp and
     * load the new sp from g_switch_target->sp.  Also update
     * g_current_thread = g_switch_target.  Clear g_switch_target.
     *
     * On the very first switch (EAS_SYS_START) g_current_thread is
     * NULL, so there is nowhere to save the current sp -- we just
     * load the new one. */
    la      t0, g_switch_target
    ld      t1, 0(t0)              /* t1 = g_switch_target */
    beqz    t1, 2f                 /* no switch requested */

    la      t2, g_current_thread
    ld      t3, 0(t2)              /* t3 = g_current_thread */
    beqz    t3, 1f                 /* first switch: no current to save */

    sd      sp, EAS_THREAD_SP_OFFSET(t3)   /* current->sp = sp */

1:
    /* Update g_current_thread = g_switch_target. */
    sd      t1, 0(t2)

    /* Load new sp from g_switch_target->sp. */
    ld      sp, EAS_THREAD_SP_OFFSET(t1)

    /* Clear g_switch_target. */
    sd      zero, 0(t0)

2:
    /* Restore mepc and mstatus. */
    ld      t0, EAS_RV_TF_MEPC(sp)
    ld      t1, EAS_RV_TF_MSTATUS(sp)
    csrw    mepc, t0
    csrw    mstatus, t1

    /* Restore callee-saved registers. */
    ld      s0,  EAS_RV_TF_S0(sp)
    ld      s1,  EAS_RV_TF_S1(sp)
    ld      s2,  EAS_RV_TF_S2(sp)
    ld      s3,  EAS_RV_TF_S3(sp)
    ld      s4,  EAS_RV_TF_S4(sp)
    ld      s5,  EAS_RV_TF_S5(sp)
    ld      s6,  EAS_RV_TF_S6(sp)
    ld      s7,  EAS_RV_TF_S7(sp)
    ld      s8,  EAS_RV_TF_S8(sp)
    ld      s9,  EAS_RV_TF_S9(sp)
    ld      s10, EAS_RV_TF_S10(sp)
    ld      s11, EAS_RV_TF_S11(sp)

    /* Restore caller-saved registers. */
    ld      ra,  EAS_RV_TF_RA(sp)
    ld      t0,  EAS_RV_TF_T0(sp)
    ld      t1,  EAS_RV_TF_T1(sp)
    ld      t2,  EAS_RV_TF_T2(sp)
    ld      t3,  EAS_RV_TF_T3(sp)
    ld      t4,  EAS_RV_TF_T4(sp)
    ld      t5,  EAS_RV_TF_T5(sp)
    ld      t6,  EAS_RV_TF_T6(sp)
    ld      a0,  EAS_RV_TF_A0(sp)
    ld      a1,  EAS_RV_TF_A1(sp)
    ld      a2,  EAS_RV_TF_A2(sp)
    ld      a3,  EAS_RV_TF_A3(sp)
    ld      a4,  EAS_RV_TF_A4(sp)
    ld      a5,  EAS_RV_TF_A5(sp)
    ld      a6,  EAS_RV_TF_A6(sp)
    ld      a7,  EAS_RV_TF_A7(sp)

    addi    sp, sp, EAS_RV_TF_SIZE
    mret
    .size   g_trap_vector, .-g_trap_vector

    .section .note.GNU-stack,"",@progbits
