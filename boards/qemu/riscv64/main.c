/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief QEMU virt board main entry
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

#include <eas/net/ethernet.h>
#include <eas/net/net.h>
#include <eas/net/net_config.h>
#include <eas/net/net_if.h>

#include <generated/dt_devices.h>

static struct eas_thread g_main_thread;
static char g_main_stack[CONFIG_MAIN_STACK_SIZE];

static void main_entry(void *arg)
{
	(void)arg;

	printk("\n[eastra] main_entry...\n");

	eas_shell_init();

#ifdef CONFIG_E1000
	/* Stack first, then the late DT phase (the e1000 template
	 * declares "late": the driver claims the interface and opens
	 * the RX path), then the deployment configuration.  No
	 * board-level NIC facts here (no PHY to sequence), so no
	 * board_eth_init step between them. */
	if (net_init() != 0)
		printk("[eastra] net stack init failed\n");
	else if (dt_init_late() != 0)
		printk("[eastra] eth0 init failed\n");
	else if (net_config_init() != 0)
		printk("[eastra] eth0 config failed\n");
	else
		printk("[eastra] eth0 up\n");
#endif

	for (;;) {
		eas_thread_sleep(5000);
	}
}

void eas_board_main(void)
{
	/* eas_boot() has already run eas_kernel_init(), so the clock
	 * tick handler is registered before the timer fires.  Here we
	 * just create the first threads and start the scheduler. */

	eas_thread_create(&g_main_thread, "main", EAS_THREAD_PRIO_MAIN, g_main_stack,
			  sizeof(g_main_stack), main_entry, NULL);

	eas_kernel_start();

	/* Should never reach here. */
	for (;;)
		arch_cpu_idle();
}
