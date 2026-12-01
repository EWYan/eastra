/* SPDX-License-Identifier: Apache-2.0 */
#include <eas/arch.h>
#include <eas/syscall.h>
#include "sched.h"
#include "tricore.h"

void arch_syscall_yield(void)
{
	register uint32_t nr __asm__("d8") = EAS_SYS_YIELD;

	__asm__ volatile("syscall 0" : "+d"(nr) : : "memory", "a11");
}

void arch_syscall_start(struct eas_thread *thread)
{
	register uint32_t nr __asm__("d8") = EAS_SYS_START;
	register uint32_t arg __asm__("d9") = (uint32_t)thread;

	__asm__ volatile("syscall 0" : "+d"(nr), "+d"(arg) : : "memory", "a11");
}

uint32_t tc_syscall_handler(uint32_t lower)
{
	if (!tc_context_valid(lower))
		tc_fatal(6, 0xff);
	uint32_t upper = tc_csa_addr(lower)[0];
	uint32_t *frame = tc_csa_addr(upper);

	switch (frame[4]) { /* saved D8 */
		case EAS_SYS_YIELD:
			ksched_resched();
			break;
		case EAS_SYS_START:
			if (g_current_thread != NULL)
				tc_fatal(6, EAS_SYS_START);
			g_switch_target = (struct eas_thread *)frame[5];
			break;
		default:
			tc_fatal(6, frame[4]);
	}
	/* SYSCALL stores the continuation PC; unlike RISC-V ECALL, no PC increment. */
	return tc_context_switch(lower);
}
