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
#include "eas/shell.h"
#include <eas/sys/printk.h>

#include <eas/drivers/gpio.h>
#include <eas/thread.h>
#include <eas/clock.h>
#include <eas/arch.h>
#include <eas/kernel.h>

#ifdef CONFIG_ETH_STM32
#include <eas/net/ethernet.h>
#include <eas/net/net.h>
#include <eas/net/net_config.h>
#include <eas/net/net_if.h>
#include <generated/dt_devices.h>
#endif

static struct eas_thread g_main_thread;
static char g_main_stack[CONFIG_MAIN_STACK_SIZE];

#ifdef CONFIG_ETH_STM32
/** Thread-context Ethernet bring-up: everything the PHY and NIC
 *  need after eas_board_init() has pinned the hardware in place.
 *  The PHY release timing must run here -- eas_board_init() runs
 *  before the scheduler, where eas_thread_sleep() is unavailable.
 *  The interface itself (binding, RX open) is the driver's; the
 *  addresses are this network's deployment facts, applied after
 *  the hardware is up. */
static void board_eth_init(void)
{
	if (net_init() != 0) {
		printk("[eastra] net stack init failed\n");
		return;
	}

	/* Release the PHY from the hard reset asserted by
	 * eas_board_init(): the YT8512C needs the pulse held long
	 * enough (the RC on the line stretches it anyway) and then
	 * ~100 ms to come alive before the first MDIO access.  This
	 * runs in thread context so the settle delays ride the kernel
	 * tick -- eas_board_init() predates the scheduler. */
	eas_thread_sleep(20);
	gpio_set(DT_GPIOD, 3u, true);
	eas_thread_sleep(100);

	/* Late-phase DT bring-up: the ethernet template declares
	 * "late", and this is the exact right moment for it -- net
	 * stack up, PHY released and settled.  The driver claims the
	 * interface (unaddressed) and opens the RX path. */
	if (dt_init_late() != 0) {
		printk("[eastra] eth0 init failed\n");
		return;
	}

	/* Deployment addresses from Kconfig; brings the interface up
	 * as the default route. */
	if (net_config_init() == 0)
		printk("[eastra] eth0 up\n");
	else
		printk("[eastra] eth0 config failed\n");
}
#endif

static void main_entry(void *arg)
{
	(void)arg;

	printk("[eastra] main_entry... (armv7-m @ 168 MHz)\n");

	eas_shell_init();

#ifdef CONFIG_ETH_STM32
	board_eth_init();
#endif

	for (;;) {
		eas_thread_sleep(5000);
	}
}

void eas_board_main(void)
{
	/* eas_boot() has already run eas_kernel_init(), so the clock
	 * tick handler is registered before the timer fires. */

	eas_thread_create(&g_main_thread, "main", EAS_THREAD_PRIO_MAIN, g_main_stack,
			  sizeof(g_main_stack), main_entry, NULL);

	eas_kernel_start();

	/* Should never reach here. */
	for (;;)
		arch_cpu_idle();
}
