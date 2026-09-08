/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief ARMv7-M interrupt control
 *
 * Critical sections mask interrupts through PRIMASK (the simplest
 * M-profile lock: a single bit, no priority games).  The lock key is
 * the previous PRIMASK value, so nested locks restore correctly.
 */

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>

#include <eas/config.h>
#include <eas/arch.h>

#include "armv7m.h"
#include "armv7m_irq.h"

volatile unsigned int g_isr_nest_count;

unsigned int arch_irq_lock(void)
{
	unsigned int primask;

	__asm volatile("mrs %0, primask\n"
		       "cpsid i"
		       : "=r"(primask)
		       :
		       : "memory");
	return primask;
}

void arch_irq_restore(unsigned int key)
{
	__asm volatile("msr primask, %0" : : "r"(key) : "memory");
}

bool arch_irq_enabled(void)
{
	unsigned int primask;

	__asm volatile("mrs %0, primask" : "=r"(primask));
	return primask == 0;
}

bool arch_in_isr(void)
{
	return g_isr_nest_count > 0;
}

/* ---------------- kernel IRQ plumbing --------------------------- */

/** DT 'interrupts' cells carry the 0-based NVIC external number;
 *  kernel IRQ = EAS_IRQ_ARM_EXT_BASE + nvic. */
int arch_irq_hw_to_irq(unsigned int hw_irq)
{
	if (hw_irq >= CONFIG_NR_IRQS - EAS_IRQ_ARM_EXT_BASE)
		return -EINVAL;
	return EAS_IRQ_ARM_EXT_BASE + hw_irq;
}

int arch_irq_connect(unsigned int hw_irq, unsigned int prio)
{
	if (hw_irq >= CONFIG_NR_IRQS - EAS_IRQ_ARM_EXT_BASE)
		return -EINVAL;

	armv7m_irq_nvic_set_prio(hw_irq, prio ? prio : 1);
	armv7m_irq_nvic_enable(hw_irq);
	return 0;
}

int arch_irq_disconnect(unsigned int hw_irq)
{
	if (hw_irq >= CONFIG_NR_IRQS - EAS_IRQ_ARM_EXT_BASE)
		return -EINVAL;

	armv7m_irq_nvic_disable(hw_irq);
	return 0;
}
