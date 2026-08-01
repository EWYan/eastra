/*
 * Copyright (c) 2026 eastra contributors
 */

/**
 * @file
 * @brief QEMU virt M-mode boot entry (RV32)
 *
 * QEMU jumps here at 0x80000000 in M-mode with a0=mhartid, a1=fdt.
 * Only hart 0 boots; any other hart parks.  We set up gp, the trap
 * vector, the boot stack, clear BSS, and jump to qemu_system_init()
 * followed by the C-level main.
 */

#include "../../../arch/riscv/include/riscv_encoding.h"

    .section .text.boot
    .global _boot
    .type   _boot, @function

    .extern __global_pointer$
    .extern __bss_start__
    .extern __bss_end__
    .extern __isr_stack_top__
    .extern g_trap_vector
    .extern qemu_system_init
    .extern qemu_main

_boot:
.option push
.option norelax
    /* Disable all interrupts until the kernel is ready. */
    csrw    mie, zero
    csrw    mip, zero

    /* Only hart 0 boots; park any others. */
    csrr    t0, mhartid
    bnez    t0, park

    /* Clear MIE; the scheduler re-enables it on the first context
     * switch (arch_syscall_start -> trap -> mret with MPIE set). */
    li      t1, 8
    csrc    mstatus, t1

    /* Global pointer (relaxation off so gp is set literally). */
    la      gp, __global_pointer$
.option pop

    /* Trap vector. */
    la      t0, g_trap_vector
    csrw    mtvec, t0

    /* Boot / ISR stack. */
    la      sp, __isr_stack_top__

    /* Clear BSS. */
    la      t0, __bss_start__
    la      t1, __bss_end__
1:
    bgeu    t0, t1, 2f
    REG_S   zero, 0(t0)
    addi    t0, t0, SZREG
    j       1b
2:

    call    qemu_system_init
    call    qemu_main

park:
    wfi
    j       park
    .size   _boot, .-_boot

    .section .note.GNU-stack,"",@progbits
