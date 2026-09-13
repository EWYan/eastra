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

#include <eas/thread.h>
#include <eas/clock.h>
#include <eas/arch.h>
#include <eas/kernel.h>

#ifdef CONFIG_ETH_STM32
#include <eas/net/ethernet.h>
#include <eas/net/net.h>
#include <eas/net/net_if.h>

#include <generated/dt_devices.h>
#endif

static struct eas_thread g_main_thread;
static char g_main_stack[CONFIG_MAIN_STACK_SIZE];

static void main_entry(void *arg)
{
	(void)arg;

	printk("[eastra] main_entry... (armv7-m @ 168 MHz)\n");

	eas_shell_init();

#ifdef CONFIG_ETH_STM32
	/* Register the interface BEFORE the device init opens the RX
	 * interrupt: the ISR resolves iface->dev on the first frame,
	 * which can arrive between DMA start and net_if_add().  The
	 * Kconfig values are host byte order; the stack stores
	 * network byte order (as NET_MAKE_IP produces), so swap. */
	net_init();
	{
		static struct net_if eth_if;

		if (net_if_add(&eth_if, DT_ETH0, net_eth_dev_init, NULL,
			       net_htonl(CONFIG_NET_STATIC_IP),
			       net_htonl(CONFIG_NET_STATIC_NETMASK),
			       net_htonl(CONFIG_NET_STATIC_GW)) != NULL) {
			if (DT_ETH0_INIT() == 0) {
				net_if_set_up(&eth_if);
				net_if_set_default(&eth_if);
				printk("[eastra] eth0 up\n");
			} else {
				net_if_remove(&eth_if);
				printk("[eastra] eth0 init failed\n");
			}
		}
	}
#endif

	for (;;) {
		eas_thread_sleep(5000);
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
