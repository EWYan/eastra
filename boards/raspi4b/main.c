/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief Raspberry Pi 4B board main entry
 *
 * Board hook called by eas_boot() after eas_board_init().  Creates
 * the main thread and starts the scheduler.  The scheduler never
 * returns.
 */

#include <eas/config.h>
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
	(void)arg;

	printk("\n[eastra] main_entry... (raspi4b)\n");

	eas_shell_init();

	for (;;) {
		eas_thread_sleep(5000);
	}
}

void eas_board_main(void)
{
	eas_thread_create(&g_main_thread, "main", EAS_THREAD_PRIO_MAIN, g_main_stack,
			  sizeof(g_main_stack), main_entry, NULL);

	eas_kernel_start();

	for (;;)
		arch_cpu_idle();
}
