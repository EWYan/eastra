/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
  * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file
 * @brief ARM64 generic timer (CNTP) tick source
 *
 * The EL1 physical timer drives the kernel clock tick: CNTFRQ_EL0
 * gives the counter frequency, CNTP_CVAL_EL0 the next deadline and
 * CNTP_CTL_EL0 the enable bit.  The deadline arrives as GIC PPI id
 * 30 (see gic.c).  The kernel clock ISR calls arch_timer_rearm() to
 * schedule the next deadline.
 */

#include <eas/config.h>
#include <eas/arch.h>
#include "sysreg.h"

static uint64_t timer_interval;

void arch_timer_init(void)
{
	uint64_t freq = SYSREG_READ(cntfrq_el0);

	timer_interval = freq / CONFIG_TICKS_PER_SEC;
	if (timer_interval == 0)
		timer_interval = 1;

	SYSREG_WRITE(cntp_cval_el0, SYSREG_READ(cntpct_el0) + timer_interval);
	SYSREG_WRITE(cntp_ctl_el0, 1u); /* ENABLE, not masked */
}

void arch_timer_rearm(void)
{
	uint64_t now = SYSREG_READ(cntpct_el0);

	SYSREG_WRITE(cntp_cval_el0, now + timer_interval);
}
