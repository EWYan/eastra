/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief RISC-V machine trap vector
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
 *
 * Register save/restore uses REG_S/REG_L macros (sd/ld on RV64,
 * sw/lw on RV32) so the same source serves both XLENs.
 */

#include <riscv_encoding.h>
#include <riscv_context.h>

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
    addi    sp, sp, -RISCV_TF_SIZE

    /* Caller-saved registers (ra + t0-t6 + a0-a7). */
    REG_S   ra,  RISCV_TF_RA(sp)
    REG_S   t0,  RISCV_TF_T0(sp)
    REG_S   t1,  RISCV_TF_T1(sp)
    REG_S   t2,  RISCV_TF_T2(sp)
    REG_S   t3,  RISCV_TF_T3(sp)
    REG_S   t4,  RISCV_TF_T4(sp)
    REG_S   t5,  RISCV_TF_T5(sp)
    REG_S   t6,  RISCV_TF_T6(sp)
    REG_S   a0,  RISCV_TF_A0(sp)
    REG_S   a1,  RISCV_TF_A1(sp)
    REG_S   a2,  RISCV_TF_A2(sp)
    REG_S   a3,  RISCV_TF_A3(sp)
    REG_S   a4,  RISCV_TF_A4(sp)
    REG_S   a5,  RISCV_TF_A5(sp)
    REG_S   a6,  RISCV_TF_A6(sp)
    REG_S   a7,  RISCV_TF_A7(sp)

    /* Callee-saved registers (s0-s11). */
    REG_S   s0,  RISCV_TF_S0(sp)
    REG_S   s1,  RISCV_TF_S1(sp)
    REG_S   s2,  RISCV_TF_S2(sp)
    REG_S   s3,  RISCV_TF_S3(sp)
    REG_S   s4,  RISCV_TF_S4(sp)
    REG_S   s5,  RISCV_TF_S5(sp)
    REG_S   s6,  RISCV_TF_S6(sp)
    REG_S   s7,  RISCV_TF_S7(sp)
    REG_S   s8,  RISCV_TF_S8(sp)
    REG_S   s9,  RISCV_TF_S9(sp)
    REG_S   s10, RISCV_TF_S10(sp)
    REG_S   s11, RISCV_TF_S11(sp)

    /* Save mepc and mstatus into the frame so a context switch can
     * restore them from the next thread's frame.  The handler may
     * also modify mepc in the frame (e.g. ecall advances it past the
     * ecall instruction). */
    csrr    t0, mepc
    csrr    t1, mstatus
    REG_S   t0, RISCV_TF_MEPC(sp)
    REG_S   t1, RISCV_TF_MSTATUS(sp)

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
    REG_L   t2, 0(s1)
    beqz    t2, 1f              /* boot: no switch */
    la      sp, __isr_stack_top__   /* else sp = ISR stack top */
1:
    call    riscv_trap_handler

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
    REG_L   t1, 0(t0)              /* t1 = g_switch_target */
    beqz    t1, 2f                 /* no switch requested */

    REG_L   t3, 0(s1)              /* t3 = g_current_thread */
    beqz    t3, 1f                 /* first switch: no current to save */

    REG_S   sp, EAS_THREAD_SP_OFFSET(t3)   /* current->sp = sp */

1:
    /* Update g_current_thread = g_switch_target. */
    REG_S   t1, 0(s1)

    /* Load new sp from g_switch_target->sp. */
    REG_L   sp, EAS_THREAD_SP_OFFSET(t1)

    /* Clear g_switch_target. */
    REG_S   zero, 0(t0)

2:
    /* Restore mepc and mstatus. */
    REG_L   t0, RISCV_TF_MEPC(sp)
    REG_L   t1, RISCV_TF_MSTATUS(sp)
    csrw    mepc, t0
    csrw    mstatus, t1

    /* Restore callee-saved registers. */
    REG_L   s0,  RISCV_TF_S0(sp)
    REG_L   s1,  RISCV_TF_S1(sp)
    REG_L   s2,  RISCV_TF_S2(sp)
    REG_L   s3,  RISCV_TF_S3(sp)
    REG_L   s4,  RISCV_TF_S4(sp)
    REG_L   s5,  RISCV_TF_S5(sp)
    REG_L   s6,  RISCV_TF_S6(sp)
    REG_L   s7,  RISCV_TF_S7(sp)
    REG_L   s8,  RISCV_TF_S8(sp)
    REG_L   s9,  RISCV_TF_S9(sp)
    REG_L   s10, RISCV_TF_S10(sp)
    REG_L   s11, RISCV_TF_S11(sp)

    /* Restore caller-saved registers. */
    REG_L   ra,  RISCV_TF_RA(sp)
    REG_L   t0,  RISCV_TF_T0(sp)
    REG_L   t1,  RISCV_TF_T1(sp)
    REG_L   t2,  RISCV_TF_T2(sp)
    REG_L   t3,  RISCV_TF_T3(sp)
    REG_L   t4,  RISCV_TF_T4(sp)
    REG_L   t5,  RISCV_TF_T5(sp)
    REG_L   t6,  RISCV_TF_T6(sp)
    REG_L   a0,  RISCV_TF_A0(sp)
    REG_L   a1,  RISCV_TF_A1(sp)
    REG_L   a2,  RISCV_TF_A2(sp)
    REG_L   a3,  RISCV_TF_A3(sp)
    REG_L   a4,  RISCV_TF_A4(sp)
    REG_L   a5,  RISCV_TF_A5(sp)
    REG_L   a6,  RISCV_TF_A6(sp)
    REG_L   a7,  RISCV_TF_A7(sp)

    addi    sp, sp, RISCV_TF_SIZE
    mret
    .size   g_trap_vector, .-g_trap_vector

    .section .note.GNU-stack,"",@progbits
