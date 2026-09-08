/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief ARMv7-M system tick (kernel clock)
 *
 * The 24-bit down-counting SysTick runs periodic with
 * CLKSOURCE = processor clock (HCLK), so the reload value is
 * CONFIG_ARM_SYSTICK_HZ / CONFIG_TICKS_PER_SEC.  On a chip whose
 * reset clock tree feeds HCLK from a default source (the STM32L4
 * reset state is MSI 4 MHz, which QEMU models), no PLL bring-up is
 * needed for a working tick.
 */

#include <stdint.h>

#include <eas/config.h>
#include <eas/arch.h>

#include "armv7m.h"

void arch_timer_init(void)
{
	uint32_t reload = CONFIG_ARM_SYSTICK_HZ / CONFIG_TICKS_PER_SEC;

	if (reload < 2)
		reload = 2;
	if (reload > 0x1000000u) /* 24-bit counter */
		reload = 0x1000000u;

	armv7m_write(ARMV7M_SYST_RVR, reload - 1u);
	armv7m_write(ARMV7M_SYST_CVR, 0);
	armv7m_write(ARMV7M_SYST_CSR,
		     ARMV7M_SYST_CSR_ENABLE | ARMV7M_SYST_CSR_TICKINT | ARMV7M_SYST_CSR_CLKSOURCE);
}

void arch_timer_rearm(void)
{
	/* Periodic mode re-arms itself; read CSR to swallow any
	 * latched COUNTFLAG. */
	(void)armv7m_read(ARMV7M_SYST_CSR);
}
