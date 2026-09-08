/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief ARMv7-M CPU idle
 *
 * wfi parks the core until the next interrupt (tick or device).
 * PRIMASK state is untouched, so masked-interrupt callers stay
 * masked.
 */

#include <eas/arch.h>

void arch_cpu_idle(void)
{
	__asm volatile("wfi" : : : "memory");
}
