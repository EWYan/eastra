/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief ARM64 interrupt masking, ISR context tracking, and arch IRQ hooks
 *
 * arch_irq_lock() / arch_irq_restore() / arch_irq_enabled() manipulate
 * the PSTATE.I bit (via DAIF).  The "key" returned by
 * arch_irq_lock() is the previous DAIF so the matching restore puts
 * it back exactly.
 *
 * g_isr_nest_count is incremented by the vector entry and decremented
 * on exit; arch_in_isr() reports it (eas_thread_sleep refuses to run
 * from ISR context).
 *
 * The arch IRQ hooks bridge the kernel IRQ API to the GIC.
 */

#include <eas/config.h>
#include <eas/arch.h>
#include <eas/irq.h>
#include "sysreg.h"
#include "arm64_irq.h"
#include "gic.h"

volatile unsigned int g_isr_nest_count;

unsigned int arch_irq_lock(void)
{
	unsigned int prev = ARM64_DAIF_GET();
	__asm__ volatile("msr daifset, #2" ::: "memory"); /* mask I */
	return prev;
}

void arch_irq_restore(unsigned int key)
{
	/* DAIF.I set in the key means interrupts were masked when
	 * arch_irq_lock() ran: re-mask.  Clear means they were enabled:
	 * unmask. */
	if (key & ARM64_DAIF_I)
		__asm__ volatile("msr daifset, #2" ::: "memory");
	else
		__asm__ volatile("msr daifclr, #2" ::: "memory");
}

bool arch_irq_enabled(void)
{
	return (ARM64_DAIF_GET() & ARM64_DAIF_I) == 0;
}

bool arch_in_isr(void)
{
	return g_isr_nest_count > 0;
}

/* ---- Arch IRQ hooks ------------------------------------------------------*/

/** Map a GIC interrupt id to a kernel IRQ number (-1 if unrouted). */
static int gic_id_to_irq(unsigned int id)
{
	if (id == ARM64_TIMER_PPI_ID)
		return EAS_IRQ_ARM_TIMER;
	if (id >= ARM64_GIC_SPI_BASE)
		return EAS_IRQ_ARM_EXT_BASE + (int)(id - ARM64_GIC_SPI_BASE);
	return -1;
}

int arch_irq_hw_to_irq(unsigned int hw_irq)
{
	return gic_id_to_irq(hw_irq);
}

int arch_irq_connect(unsigned int hw_irq, unsigned int prio)
{
	(void)prio;
	if (gic_id_to_irq(hw_irq) < 0)
		return -1;
	gic_irq_enable(hw_irq);
	return 0;
}

int arch_irq_disconnect(unsigned int hw_irq)
{
	if (gic_id_to_irq(hw_irq) < 0)
		return -1;
	gic_irq_disable(hw_irq);
	return 0;
}
