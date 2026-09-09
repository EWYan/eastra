/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief ARM64 boot entry
 *
 * _start is entered at the board's load address (linked first via the
 * .text.boot section).  QEMU virt starts CPU0 at the highest
 * implemented exception level: EL2 when the machine has
 * virtualization=on, EL1 otherwise (the board's default QEMU command
 * line).  Secondary cores are parked.  When booted at EL2 the boot
 * drops to EL1 (SPSel = 1, DAIF masked, EL1 physical timer/counter
 * access enabled) before continuing; at EL1 it points VBAR_EL1 at the
 * exception vector table (vector.S), clears BSS, then calls the
 * kernel boot entry eas_boot() (kernel/init.c), which sequences board
 * bring-up and kernel initialization.
 *
 * The register save/restore, class handlers and the context-switch
 * exit live in vector.S.
 */

#include "arm64_context.h"

    .section .text.boot
    .global _start
    .type _start, @function
    .extern __bss_start__
    .extern __bss_end__
    .extern __isr_stack_top__
    .extern g_trap_vector
    .extern eas_boot

_start:
	/* Park secondary cores (MPIDR affinity != 0). */
	mrs x0, mpidr_el1
	ubfx x0, x0, #0, #12
	cbnz x0, park

	/* Set up a valid stack and vector early so any fault during the
	 * EL drop (e.g. an MMIO trap on raspi4b) doesn't cascade into
	 * a double fault with an invalid sp.  These are overwritten once
	 * we reach EL1. */
	ldr x0, =__isr_stack_top__
	mov sp, x0
	mrs x0, CurrentEL
	cmp x0, #0xc
	b.eq 1f
	cmp x0, #0x8
	b.eq 2f
	/* Already at EL1: install the EL1 vector and continue. */
	ldr x0, =g_trap_vector
	msr vbar_el1, x0
	b el1_init
1:	/* EL3: install vector, then drop to EL2. */
	ldr x0, =g_trap_vector
	msr vbar_el3, x0
	b drop_to_el2
2:	/* EL2: install vector, then drop to EL1. */
	ldr x0, =g_trap_vector
	msr vbar_el2, x0
	b drop_to_el1

el1_init:
	/* EL1 entry: use SP_EL1, mask DAIF, install the vector. */
	msr spsel, #1
	msr daifset, #0xF
	ldr x0, =g_trap_vector
	msr vbar_el1, x0

	/* Allow FP/SIMD access at EL1 (CPACR_EL1.FPEN = no trap): the
	 * kernel builds without -mgeneral-regs-only (printk %f uses
	 * double arithmetic), and the reset FPEN traps every FP
	 * instruction. */
	mrs x0, cpacr_el1
	orr x0, x0, #(0x3 << 20)
	msr cpacr_el1, x0
	isb

	/* Boot / ISR stack. */
	ldr x0, =__isr_stack_top__
	mov sp, x0

	/* Clear BSS. */
	ldr x0, =__bss_start__
	ldr x1, =__bss_end__
1:
	cmp x0, x1
	b.hs 2f
	str xzr, [x0], #8
	b 1b
2:
	/* Poison the ISR stack (TEMP DEBUG: low-canary check per tick).
	 * Must run before any frame is pushed: eas_board_init's own frame
	 * lives at the top of this stack. */
	ldr x0, =__isr_stack_bottom__
	ldr x1, =__isr_stack_top__
	mov x2, #0xabab
	movk x2, #0xabab, lsl #16
3:
	cmp x0, x1
	b.hs 4f
	str x2, [x0], #8
	b 3b
4:
	bl eas_boot

park:
	wfi
	b park
	.size _start, .-_start

/**
 * EL3 -> EL1 drop: give EL1 access to the physical counter/timer
 * (CNTP* registers, GIC PPI 30) via the EL2 control registers, then
 * eret directly to EL1 init.
 */
drop_to_el2:
	/* SCR_EL3.RW=1 so lower ELs run AArch64; NS=1 for non-secure. */
	mov x0, #(1 << 10) | (1 << 0)
	msr scr_el3, x0
	isb
	mrs x0, cnthctl_el2
	orr x0, x0, #0x3 /* EL1PCTEN | EL1PCEN */
	msr cnthctl_el2, x0
	ldr x0, =drop_to_el1
	msr elr_el3, x0
	mov x0, #0x3c9 /* M = EL2h, DAIF masked */
	msr spsr_el3, x0
	eret

/**
 * EL2 -> EL1 drop: give EL1 access to the physical counter/timer
 * (CNTP* registers, GIC PPI 30) and eret into the EL1 init above with
 * SPSR = EL1h + DAIF masked.
 */
drop_to_el1:
	/* HCR_EL2.RW=1 so EL1 runs AArch64. */
	mrs x0, hcr_el2
	orr x0, x0, #(1 << 31)
	msr hcr_el2, x0
	isb
	mrs x0, cnthctl_el2
	orr x0, x0, #0x3 /* EL1PCTEN | EL1PCEN */
	msr cnthctl_el2, x0
	ldr x0, =el1_init
	msr elr_el2, x0
	mov x0, #0x3c5 /* M = EL1h, DAIF masked */
	msr spsr_el2, x0
	eret

    .section .note.GNU-stack,"",@progbits
