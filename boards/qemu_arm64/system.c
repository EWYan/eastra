/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief QEMU virt aarch64 board initialization
 *
 * Called from head.S after BSS is cleared and the boot stack is set
 * up.  Initializes the console UART (PL011, poll + interrupt driven),
 * the kernel heap, then calls eas_kernel_init() -- which registers
 * the clock tick handler and arms the generic timer.  Interrupts are
 * left disabled here; the first eret into the initial thread enables
 * them (SPSR I bit clear in the thread's initial frame).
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
	/* GIC first: the device init hook below connects the PL011
	 * interrupt line, and eas_kernel_init() arms the timer whose PPI
	 * must be routable.  (The ISR stack is poisoned from head.S
	 * before any frame exists on it.) */
	gic_init();

	/* Console UART: the DT-generated PL011 instance's uniform init
	 * hook programs the UART and registers its ISR; then select it
	 * as the early polling console for printk/trap output. */
	DT_ALIAS_serial0_INIT();
	uart_console_set(&DT_CONSOLE);
	printk("\n[eastra] qemu_arm64 boot\n");

	/* Kernel heap over the RAM region carved out by the linker script. */
	eas_malloc_init(__heap_start__, (size_t)(__heap_end__ - __heap_start__));

	/* Interrupt-driven console stream on top of the UART. */
	/*console_init(&DT_CONSOLE);*/ /* TEMP DEBUG: RX path disabled */

	eas_kernel_init();
}
