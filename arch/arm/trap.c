/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief ARMv7-M exception dispatchers (C side)
 *
 * Everything the asm entry in head.S calls: SVC (syscall) decode,
 * SysTick and NVIC dispatch into the kernel IRQ table, and the
 * fault printer.  Scheduling requests never switch directly -- they
 * set g_switch_target and let the asm exit tail pend PendSV.
 */

#include <eas/config.h>
#include <eas/arch.h>
#include <eas/irq.h>
#include <eas/syscall.h>
#include <eas/sys/printk.h>

#include "armv7m.h"
#include "armv7m_context.h"
#include "armv7m_irq.h"

#include "sched.h"

/* ---------------- SVC / syscall --------------------------------- */

void armv7m_svc_dispatch(uint32_t *frame)
{
	/* The asm entry passes the stacked basic frame; the syscall
	 * number rides r3 and the argument r0 (see syscall.c).
	 * Hardware stacks the return pc past the svc instruction, so
	 * no fixup is needed here. */
	uint32_t nr = frame[ARMV7M_HW_R3];

	g_isr_nest_count++;

	switch (nr) {
		case EAS_SYS_YIELD:
			ksched_resched();
			break;
		case EAS_SYS_START:
			g_switch_target = (struct eas_thread *)frame[ARMV7M_HW_R0];
			break;
		default:
			printk("[arm] unknown syscall %u\n", nr);
			break;
	}

	g_isr_nest_count--;
}

/* ---------------- SysTick --------------------------------------- */

void armv7m_systick_dispatch(void)
{
	g_isr_nest_count++;
	eas_irq_dispatch(EAS_IRQ_ARM_SYS_TICK);
	g_isr_nest_count--;
}

/* ---------------- external interrupts --------------------------- */

void armv7m_irq_dispatch(unsigned int hw_irq)
{
	g_isr_nest_count++;
	eas_irq_dispatch(EAS_IRQ_ARM_EXT_BASE + hw_irq);
	g_isr_nest_count--;
}

/* ---------------- faults ---------------------------------------- */

/**
 * Print the fault context and park.  @p exc_return's bit 2 told the
 * asm entry which stack holds the frame (already resolved, passed
 * as @p frame).
 */
void armv7m_fault(uint32_t *frame, uint32_t exc_return)
{
	uint32_t cfsr = armv7m_read(ARMV7M_SCB_CFSR);
	uint32_t hfsr = armv7m_read(ARMV7M_SCB_HFSR);

	printk("\n[arm] fault: exc_return=%08x\n", exc_return);
	printk("[arm] pc=%08x lr=%08x xpsr=%08x\n", frame[ARMV7M_HW_PC], frame[ARMV7M_HW_LR],
	       frame[ARMV7M_HW_PSR]);
	printk("[arm] cfsr=%08x hfsr=%08x bfar=%08x mmfar=%08x\n", cfsr, hfsr,
	       armv7m_read(ARMV7M_SCB_BFAR), armv7m_read(ARMV7M_SCB_MMFAR));

	for (;;)
		arch_cpu_idle();
}
