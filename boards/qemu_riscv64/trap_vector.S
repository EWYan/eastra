/*
 * Copyright (c) 2026 eastra contributors
 */

/**
 * @file
 * @brief QEMU virt trap vector
 *
 * The machine trap vector (mtvec).  On entry the hardware has not saved
 * any general-purpose registers, so we spill the caller-saved set that
 * the C handler may clobber (ra + t0-t6 + a0-a7) plus mepc/mstatus onto
 * the current stack, call the C dispatcher, and restore + mret.
 *
 * Callee-saved registers (s0-s11) are preserved by C ABI and need not
 * be spilled here.
 */

#include "include/riscv_encoding.h"

    .extern g_isr_nest_count

    .text
    .align 2
    .global g_trap_vector
    .type   g_trap_vector, @function

g_trap_vector:
    /* Push caller-saved registers (ra, t0-t6, a0-a7) = 15 regs. */
    addi    sp, sp, -(16 * 8)

    sd      ra,  (0  * 8)(sp)
    sd      t0,  (1  * 8)(sp)
    sd      t1,  (2  * 8)(sp)
    sd      t2,  (3  * 8)(sp)
    sd      t3,  (4  * 8)(sp)
    sd      t4,  (5  * 8)(sp)
    sd      t5,  (6  * 8)(sp)
    sd      t6,  (7  * 8)(sp)
    sd      a0,  (8  * 8)(sp)
    sd      a1,  (9  * 8)(sp)
    sd      a2,  (10 * 8)(sp)
    sd      a3,  (11 * 8)(sp)
    sd      a4,  (12 * 8)(sp)
    sd      a5,  (13 * 8)(sp)
    sd      a6,  (14 * 8)(sp)
    sd      a7,  (15 * 8)(sp)

    /* Increment the ISR nesting depth so arch_in_isr() returns true. */
    la      t0, g_isr_nest_count
    lw      t1, 0(t0)
    addi    t1, t1, 1
    sw      t1, 0(t0)

    call    qemu_trap_handler

    /* Decrement the ISR nesting depth before returning. */
    la      t0, g_isr_nest_count
    lw      t1, 0(t0)
    addi    t1, t1, -1
    sw      t1, 0(t0)

    ld      ra,  (0  * 8)(sp)
    ld      t0,  (1  * 8)(sp)
    ld      t1,  (2  * 8)(sp)
    ld      t2,  (3  * 8)(sp)
    ld      t3,  (4  * 8)(sp)
    ld      t4,  (5  * 8)(sp)
    ld      t5,  (6  * 8)(sp)
    ld      t6,  (7  * 8)(sp)
    ld      a0,  (8  * 8)(sp)
    ld      a1,  (9  * 8)(sp)
    ld      a2,  (10 * 8)(sp)
    ld      a3,  (11 * 8)(sp)
    ld      a4,  (12 * 8)(sp)
    ld      a5,  (13 * 8)(sp)
    ld      a6,  (14 * 8)(sp)
    ld      a7,  (15 * 8)(sp)

    addi    sp, sp, (16 * 8)
    mret
    .size   g_trap_vector, .-g_trap_vector

    .section .note.GNU-stack,"",@progbits
