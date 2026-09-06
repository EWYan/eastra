/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief QEMU raspi4b board initialization
 *
 * Called from head.S after BSS is cleared and the boot stack is set
 * up.  Initializes the GIC, console UART (PL011), kernel heap, then
 * calls eas_kernel_init().  Interrupts are left disabled here; the
 * first eret into the initial thread enables them.
 */

#include <eas/config.h>
#include "board.h"

/* GIC bring-up (arch-private; declared here to keep the board from
 * reaching into the arch include tree). */
void gic_init(void);

#include <generated/dt_devices.h>
#include <eas/console.h>
#include <eas/drivers/uart.h>
#include <eas/mm.h>
#include <eas/arch.h>
#include <eas/kernel.h>
#include <eas/sys/printk.h>

extern char __isr_stack_bottom__[];
extern char __isr_stack_top__[];

void eas_board_init(void)
{
	gic_init();

	DT_ALIAS_serial0_INIT();
	uart_console_set(&DT_CONSOLE);
	printk("\n[eastra] qemu_raspi4b boot\n");

	eas_malloc_init(__heap_start__, (size_t)(__heap_end__ - __heap_start__));

	console_init(&DT_CONSOLE);

	eas_kernel_init();
}
