/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief ALIENTEK Explorer STM32F407ZGT6 board main entry
 *
 * Board hook called by eas_boot() after eas_board_init().  Creates
 * the main thread and starts the scheduler.  The scheduler never
 * returns.
 */

#include <eas/config.h>
#include "board.h"
#include "eas/shell.h"
#include <eas/sys/printk.h>

#include <eas/thread.h>
#include <eas/clock.h>
#include <eas/arch.h>
#include <eas/kernel.h>

static struct eas_thread g_main_thread;
static char g_main_stack[CONFIG_MAIN_STACK_SIZE];

static void main_entry(void *arg)
{
	unsigned led = BOARD_LED_0;

	(void)arg;

	printk("[eastra] main_entry... (armv7-m @ 168 MHz)\n");

	eas_shell_init();

	/* LED heartbeat alongside the shell. */
	for (;;) {
		board_led_set(BOARD_LED_0, 0);
		board_led_set(BOARD_LED_1, 0);
		board_led_set(led, 1);
		led = led == BOARD_LED_0 ? BOARD_LED_1 : BOARD_LED_0;

		eas_thread_sleep(500);
	}
}

void eas_board_main(void)
{
	/* eas_boot() has already run eas_kernel_init(), so the clock
	 * tick handler is registered before the timer fires. */

	eas_thread_create(&g_main_thread, "main", 20, g_main_stack, sizeof(g_main_stack),
			  main_entry, NULL);

	eas_kernel_start();

	/* Should never reach here. */
	for (;;)
		arch_cpu_idle();
}
