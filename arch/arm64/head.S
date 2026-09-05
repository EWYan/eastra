/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief ARM64 boot entry, exception vector table and context switch
 *
 * _start is entered at the board's load address (linked first via the
 * .text.boot section).  QEMU virt starts CPU0 at the highest
 * implemented exception level: EL2 when the machine has
 * virtualization=on, EL1 otherwise (the board's default QEMU command
 * line).  Secondary cores are parked.  When booted at EL2 the boot
 * drops to EL1 (SPSel = 1, DAIF masked, EL1 physical timer/counter
 * access enabled) before continuing; at EL1 it points VBAR_EL1 at the
 * vector table, clears BSS, then calls the board-supplied
 * eas_board_init() followed by eas_board_main().
 *
 * The exception vector table is the AArch64 layout: 16 slots of 128
 * bytes each (4 entry classes x 4 exception groups), 2K-aligned.
 * Following the NuttX arm64 port (arm64_vector_table.S), the register
 * save sequence is inlined into every slot (it fits well within the
 * 128-byte budget) and only the branch to the class handler
 * (sync / irq / fiq / serror) sits at the slot end.  Keeping the
 * save in the slot means the handler is entered with the full frame
 * already on the interrupted stack and no registers still live.
 *
 * Each class handler then switches to the dedicated ISR stack (saving
 * the interrupted sp across the C call, NuttX style: pass it in x0 and
 * receive the (possibly switched) frame back in x0) and calls its C
 * dispatcher.  The C dispatcher may request a context switch by
 * setting g_switch_target; the common exit performs it (save sp into
 * the current thread, load the target thread's sp) before restoring
 * the frame and eret.
 *
 * The restore path is careful about ordering: ELR/SPSR are staged
 * through scratch registers *before* the general registers are
 * reloaded, so the final ldp of x20/x21 etc. leaves the interrupted
 * thread's true register values in place (the previous implementation
 * clobbered x21/x22 with ELR/SPSR after restoring them -- corrupting
 * callee-saved state of the interrupted thread).
 */

#include "arm64_context.h"

    .section .text.boot
    .global _start
    .type _start, @function
    .extern __bss_start__
    .extern __bss_end__
    .extern __isr_stack_top__
    .extern g_trap_vector
    .extern g_isr_nest_count
    .extern g_current_thread
    .extern g_switch_target
    .extern eas_board_init
    .extern eas_board_main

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
	bl eas_board_init
	bl eas_board_main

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

/* ---- Exception vector table (VBAR_EL1) ----------------------------------*/

    .align 11
    .global g_trap_vector
    .type g_trap_vector, @function

/**
 * Save the full register set below the interrupted sp.  Like the
 * NuttX arm64_enter_exception macro this is small enough to be
 * inlined into each 128-byte vector slot.  Scratch registers x0/x1
 * are consumed for ELR/SPSR (they are re-saved from the frame).
 * The frame size is a multiple of 16 so the interrupted (ABI-aligned)
 * sp stays aligned while the C dispatcher runs.
 */
    .macro save_exception_frame xreg0, xreg1
	sub sp, sp, #ARM64_TF_SIZE
	stp x0, x1, [sp, #ARM64_TF_X0]
	stp x2, x3, [sp, #ARM64_TF_X2]
	stp x4, x5, [sp, #ARM64_TF_X4]
	stp x6, x7, [sp, #ARM64_TF_X6]
	stp x8, x9, [sp, #ARM64_TF_X8]
	stp x10, x11, [sp, #ARM64_TF_X10]
	stp x12, x13, [sp, #ARM64_TF_X12]
	stp x14, x15, [sp, #ARM64_TF_X14]
	stp x16, x17, [sp, #ARM64_TF_X16]
	stp x18, x19, [sp, #ARM64_TF_X18]
	stp x20, x21, [sp, #ARM64_TF_X20]
	stp x22, x23, [sp, #ARM64_TF_X22]
	stp x24, x25, [sp, #ARM64_TF_X24]
	stp x26, x27, [sp, #ARM64_TF_X26]
	stp x28, x29, [sp, #ARM64_TF_X28]
	str x30, [sp, #ARM64_TF_X30]
	mrs \xreg0, elr_el1
	mrs \xreg1, spsr_el1
	stp \xreg0, \xreg1, [sp, #ARM64_TF_ELR]
    .endm

/* One vector-table slot: the register save sequence inlined and a
 * branch to the class handler.  .align 7 (128) lands each slot on its
 * architectural boundary; the sequence fits the budget with room to
 * spare. */
    .macro vector_entry handler
    .align 7
	save_exception_frame x0, x1
	b	\handler
    .endm

g_trap_vector:
	/* Group 1: current EL, SP0 (cannot happen: SPSel == 1). */
	vector_entry arm64_vector_sync   /* Synchronous */
	vector_entry arm64_vector_irq    /* IRQ */
	vector_entry arm64_vector_fiq    /* FIQ  */
	vector_entry arm64_vector_serror /* SError */

	/* Group 2: current EL, SPx -- the running kernel / threads. */
	vector_entry arm64_vector_sync   /* Synchronous (incl. SVC) */
	vector_entry arm64_vector_irq    /* IRQ (timer, UART, ...)  */
	vector_entry arm64_vector_fiq    /* FIQ (GIC FIQ off, still) */
	vector_entry arm64_vector_serror /* SError */

	/* Group 3: lower EL, AArch64 (no EL0 in this port). */
	vector_entry arm64_vector_sync
	vector_entry arm64_vector_irq
	vector_entry arm64_vector_fiq
	vector_entry arm64_vector_serror

	/* Group 4: lower EL, AArch32 (no AArch32 in this port). */
	vector_entry arm64_vector_sync
	vector_entry arm64_vector_irq
	vector_entry arm64_vector_fiq
	vector_entry arm64_vector_serror
    .size g_trap_vector, .-g_trap_vector

/* ---- Exception entries ----------------------------------------------------*/

/**
 * Shared prologue for all exception classes: bump the ISR nesting
 * depth, switch to the dedicated ISR stack (staying put while still
 * booting on it -- g_current_thread == NULL -- or when already
 * nested) and call the C dispatcher with the frame pointer.  The
 * interrupted sp (frame base) is carried in x19 -- callee-saved, and
 * already spilled to the frame -- so it survives the C call.
 */
    .macro enter_exception_common handler
	ldr x20, =g_isr_nest_count
	ldr w21, [x20]
	add w21, w21, #1
	str w21, [x20]

	mov x19, sp

	cmp w21, #1
	b.hi 5f /* nested: already on the ISR stack */
	ldr x20, =g_current_thread
	ldr x20, [x20]
	cbz x20, 5f /* boot phase: no switch */
	ldr x0, =__isr_stack_top__
	mov sp, x0
5:
	mov x0, x19
	bl \handler
    .endm

arm64_vector_sync:
	enter_exception_common arm64_trap_handler
	b	arm64_exception_exit

arm64_vector_irq:
	enter_exception_common arm64_irq_handler
	b	arm64_exception_exit

arm64_vector_fiq:
	enter_exception_common arm64_fiq_handler
	b	arm64_exception_exit

arm64_vector_serror:
	enter_exception_common arm64_serror_handler
	b	arm64_exception_exit

/**
 * Common exit: back to the frame on the interrupted stack, drop the
 * nesting depth, perform a pending context switch (g_switch_target),
 * restore the register frame and eret into the (possibly switched)
 * thread.
 *
 * Ordering: ELR/SPSR are staged to the system registers *before* the
 * general registers are reloaded, so the final ldp of x21/x22 leaves
 * the interrupted thread's true values intact.
 */
arm64_exception_exit:
	mov sp, x19

	ldr x20, =g_isr_nest_count
	ldr w21, [x20]
	sub w21, w21, #1
	str w21, [x20]
	cbnz w21, 8f /* still nested: skip the context switch */

	/* x21 = &g_current_thread, x22 = switch target. */
	ldr x20, =g_switch_target
	ldr x22, [x20]
	cbz x22, 8f /* no switch requested */

	ldr x21, =g_current_thread
	ldr x1, [x21]
	cbz x1, 7f /* first switch: no current to save */

	str x19, [x1, #EAS_THREAD_SP_OFFSET] /* current->sp = frame sp */
7:
	str x22, [x21] /* g_current_thread = switch target */
	ldr x19, [x22, #EAS_THREAD_SP_OFFSET]
	mov sp, x19
	str xzr, [x20] /* g_switch_target = NULL */
8:
	/* Stage ELR/SPSR first: x21/x22 are scratch here. */
	ldp x21, x22, [sp, #ARM64_TF_ELR]
	msr elr_el1, x21
	msr spsr_el1, x22

	ldp x0, x1, [sp, #ARM64_TF_X0]
	ldp x2, x3, [sp, #ARM64_TF_X2]
	ldp x4, x5, [sp, #ARM64_TF_X4]
	ldp x6, x7, [sp, #ARM64_TF_X6]
	ldp x8, x9, [sp, #ARM64_TF_X8]
	ldp x10, x11, [sp, #ARM64_TF_X10]
	ldp x12, x13, [sp, #ARM64_TF_X12]
	ldp x14, x15, [sp, #ARM64_TF_X14]
	ldp x16, x17, [sp, #ARM64_TF_X16]
	ldp x18, x19, [sp, #ARM64_TF_X18]
	ldp x20, x21, [sp, #ARM64_TF_X20]
	ldp x22, x23, [sp, #ARM64_TF_X22]
	ldp x24, x25, [sp, #ARM64_TF_X24]
	ldp x26, x27, [sp, #ARM64_TF_X26]
	ldp x28, x29, [sp, #ARM64_TF_X28]
	ldr x30, [sp, #ARM64_TF_X30]
	add sp, sp, #ARM64_TF_SIZE
	eret

    .size arm64_exception_exit, .-arm64_exception_exit

    .section .note.GNU-stack,"",@progbits
