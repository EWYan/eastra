/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief ARMv7-M initial thread stack
 *
 * Builds a fake exception frame so the first PendSV unswitch into
 * the thread returns through the trampoline like a normal exception
 * return.  Callee-saved registers carry the entry point and the
 * argument (r5 = entry, r4 = arg) straight into the naked
 * trampoline.
 */

#include <stddef.h>
#include <stdint.h>

#include <eas/config.h>
#include <eas/arch.h>
#include <eas/thread.h>

#include "armv7m_context.h"

/* Reached with r5 = entry, r4 = arg (set by arch_stack_init).
 * When the entry returns the thread terminates itself via
 * eas_thread_exit(), which switches away; the wfi loop below is
 * only a defensive backstop. */
__attribute__((naked)) void armv7m_thread_entry_trampoline(void)
{
	__asm volatile("mov r0, r4\n"
		       "blx r5\n"
		       "movs r0, #0\n"
		       "bl eas_thread_exit\n"
		       "1:\n"
		       "wfi\n"
		       "b 1b\n"
		       :
		       :
		       : "memory");
}

void arch_stack_init(struct eas_thread *thread, void (*entry)(void *arg), void *arg)
{
	uintptr_t top = (uintptr_t)thread->stack_base + thread->stack_size;
	uint32_t *sp;

	/* EABI requires 8-byte stack alignment at public interfaces
	 * (and the hardware keeps the basic frame 8-aligned). */
	top &= ~(uintptr_t)7u;
	sp = (uint32_t *)top - ARMV7M_FRAME_WORDS;

	/* Software frame: r4 = arg, r5 = entry. */
	sp[ARMV7M_CSW_R4] = (uint32_t)(uintptr_t)arg;
	sp[ARMV7M_CSW_R5] = (uint32_t)(uintptr_t)entry;
	for (unsigned i = ARMV7M_CSW_R6; i <= ARMV7M_CSW_R11; i++)
		sp[i] = 0;

	/* Hardware basic frame: r0 = arg, pc = trampoline, xPSR with
	 * the Thumb bit (mandatory -- clear T-bit faults on M). */
	sp[ARMV7M_CHW_R0] = (uint32_t)(uintptr_t)arg;
	sp[ARMV7M_CHW_R1] = 0;
	sp[ARMV7M_CHW_R2] = 0;
	sp[ARMV7M_CHW_R3] = 0;
	sp[ARMV7M_CHW_R12] = 0;
	sp[ARMV7M_CHW_LR] = 0;
	sp[ARMV7M_CHW_PC] = (uint32_t)(uintptr_t)armv7m_thread_entry_trampoline;
	sp[ARMV7M_CHW_PSR] = ARMV7M_INITIAL_XPSR;

	eas_thread_sp_set(thread, sp);
}
