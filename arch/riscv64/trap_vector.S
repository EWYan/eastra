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
 * stack as a trap frame, switch to the dedicated ISR stack
 * (__isr_stack_top__), call the C dispatcher, switch back, and restore +
 * mret.
 *
 * The trap frame stays on the interrupted stack so the existing
 * context-switch logic (which saves/restores sp via thread->sp) is
 * unchanged; only the C handler runs on the ISR stack.  s0 (already
 * spilled to the frame, callee-saved) carries the thread sp across the
 * call.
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
    .extern __isr_stack_top__

    .text
    .align 2
    .global g_trap_vector
    .type   g_trap_vector, @function

g_trap_vector:
    /* Build the trap frame on the current stack. */
    addi    sp, sp, -RV64_TF_SIZE

    /* Caller-saved registers (ra + t0-t6 + a0-a7). */
    sd      ra,  RV64_TF_RA(sp)
    sd      t0,  RV64_TF_T0(sp)
    sd      t1,  RV64_TF_T1(sp)
    sd      t2,  RV64_TF_T2(sp)
    sd      t3,  RV64_TF_T3(sp)
    sd      t4,  RV64_TF_T4(sp)
    sd      t5,  RV64_TF_T5(sp)
    sd      t6,  RV64_TF_T6(sp)
    sd      a0,  RV64_TF_A0(sp)
    sd      a1,  RV64_TF_A1(sp)
    sd      a2,  RV64_TF_A2(sp)
    sd      a3,  RV64_TF_A3(sp)
    sd      a4,  RV64_TF_A4(sp)
    sd      a5,  RV64_TF_A5(sp)
    sd      a6,  RV64_TF_A6(sp)
    sd      a7,  RV64_TF_A7(sp)

    /* Callee-saved registers (s0-s11). */
    sd      s0,  RV64_TF_S0(sp)
    sd      s1,  RV64_TF_S1(sp)
    sd      s2,  RV64_TF_S2(sp)
    sd      s3,  RV64_TF_S3(sp)
    sd      s4,  RV64_TF_S4(sp)
    sd      s5,  RV64_TF_S5(sp)
    sd      s6,  RV64_TF_S6(sp)
    sd      s7,  RV64_TF_S7(sp)
    sd      s8,  RV64_TF_S8(sp)
    sd      s9,  RV64_TF_S9(sp)
    sd      s10, RV64_TF_S10(sp)
    sd      s11, RV64_TF_S11(sp)

    /* Save mepc and mstatus into the frame so a context switch can
     * restore them from the next thread's frame.  The handler may
     * also modify mepc in the frame (e.g. ecall advances it past the
     * ecall instruction). */
    csrr    t0, mepc
    csrr    t1, mstatus
    sd      t0, RV64_TF_MEPC(sp)
    sd      t1, RV64_TF_MSTATUS(sp)

    /* Increment the ISR nesting depth so arch_in_isr() returns true. */
    la      t0, g_isr_nest_count
    lw      t1, 0(t0)
    addi    t1, t1, 1
    sw      t1, 0(t0)

    /* Pass the frame pointer (sp) to the C handler so it can modify
     * saved mepc/mstatus in place.  Stash the thread sp in s0
     * (callee-saved, already spilled to the frame) so it survives the
     * call -- a0 is caller-saved and clobbered by the handler. */
    mv      a0, sp
    mv      s0, sp

    /* Switch to the dedicated ISR stack unless we're still in the
     * boot phase (g_current_thread == NULL) or already on it
     * (nested trap, nest_count > 1).  During boot we run on the
     * boot/ISR stack already; the first context switch (EAS_SYS_START)
     * sets g_current_thread, so every subsequent trap switches to
     * the dedicated ISR stack.  Nested traps continue stacking frames
     * on the ISR stack below the outer handler's frame, so sp must
     * not be reset to the top.
     *
     * Cache the g_current_thread address in s1 (callee-saved, already
     * spilled to the frame) for reuse in the context-switch path
     * below, avoiding a second la. */
    li      t2, 1
    bgt     t1, t2, 1f          /* nested: already on ISR stack */
    la      s1, g_current_thread
    ld      t2, 0(s1)
    beqz    t2, 1f              /* boot: no switch */
    la      sp, __isr_stack_top__   /* else sp = ISR stack top */
1:
    call    riscv64_trap_handler

    /* Back to the thread stack (trap frame). */
    mv      sp, s0

    /* Decrement the ISR nesting depth before returning. */
    la      t0, g_isr_nest_count
    lw      t1, 0(t0)
    addi    t1, t1, -1
    sw      t1, 0(t0)

    bnez    t1, 2f              /* still nested: skip context switch */

    /* If the handler requested a context switch, g_switch_target is
     * non-NULL.  Save the current sp into g_current_thread->sp and
     * load the new sp from g_switch_target->sp.  Also update
     * g_current_thread = g_switch_target.  Clear g_switch_target.
     *
     * On the very first switch (EAS_SYS_START) g_current_thread is
     * NULL, so there is nowhere to save the current sp -- we just
     * load the new one.  s1 still holds &g_current_thread from the
     * entry (callee-saved across the call). */
    la      t0, g_switch_target
    ld      t1, 0(t0)              /* t1 = g_switch_target */
    beqz    t1, 2f                 /* no switch requested */

    ld      t3, 0(s1)              /* t3 = g_current_thread */
    beqz    t3, 1f                 /* first switch: no current to save */

    sd      sp, EAS_THREAD_SP_OFFSET(t3)   /* current->sp = sp */

1:
    /* Update g_current_thread = g_switch_target. */
    sd      t1, 0(s1)

    /* Load new sp from g_switch_target->sp. */
    ld      sp, EAS_THREAD_SP_OFFSET(t1)

    /* Clear g_switch_target. */
    sd      zero, 0(t0)

2:
    /* Restore mepc and mstatus. */
    ld      t0, RV64_TF_MEPC(sp)
    ld      t1, RV64_TF_MSTATUS(sp)
    csrw    mepc, t0
    csrw    mstatus, t1

    /* Restore callee-saved registers. */
    ld      s0,  RV64_TF_S0(sp)
    ld      s1,  RV64_TF_S1(sp)
    ld      s2,  RV64_TF_S2(sp)
    ld      s3,  RV64_TF_S3(sp)
    ld      s4,  RV64_TF_S4(sp)
    ld      s5,  RV64_TF_S5(sp)
    ld      s6,  RV64_TF_S6(sp)
    ld      s7,  RV64_TF_S7(sp)
    ld      s8,  RV64_TF_S8(sp)
    ld      s9,  RV64_TF_S9(sp)
    ld      s10, RV64_TF_S10(sp)
    ld      s11, RV64_TF_S11(sp)

    /* Restore caller-saved registers. */
    ld      ra,  RV64_TF_RA(sp)
    ld      t0,  RV64_TF_T0(sp)
    ld      t1,  RV64_TF_T1(sp)
    ld      t2,  RV64_TF_T2(sp)
    ld      t3,  RV64_TF_T3(sp)
    ld      t4,  RV64_TF_T4(sp)
    ld      t5,  RV64_TF_T5(sp)
    ld      t6,  RV64_TF_T6(sp)
    ld      a0,  RV64_TF_A0(sp)
    ld      a1,  RV64_TF_A1(sp)
    ld      a2,  RV64_TF_A2(sp)
    ld      a3,  RV64_TF_A3(sp)
    ld      a4,  RV64_TF_A4(sp)
    ld      a5,  RV64_TF_A5(sp)
    ld      a6,  RV64_TF_A6(sp)
    ld      a7,  RV64_TF_A7(sp)

    addi    sp, sp, RV64_TF_SIZE
    mret
    .size   g_trap_vector, .-g_trap_vector

    .section .note.GNU-stack,"",@progbits
