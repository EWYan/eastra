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

#include "board.h"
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
	/* Bring up the net stack first (net thread + protocol state),
	 * then the NIC via its generated init macro.  One explorer
	 * detail differs from the QEMU board: the net_if is registered
	 * BEFORE the device init opens the RX interrupt (the ISR
	 * resolves iface->dev, and a frame can arrive between DMA start
	 * and here). */
	static struct net_if eth_if;

	net_init();

	/* The PHY has been held in hard reset since eas_board_init();
	 * release it here, in thread context, so the settle delays run
	 * on the kernel tick instead of an uncalibrated busy-wait. */
	board_eth_phy_release();

	net_if_add(&eth_if, DT_ETH0, net_eth_dev_init, NULL, NET_MAKE_IP(192, 168, 1, 10),
		   NET_MAKE_IP(255, 255, 255, 0), NET_MAKE_IP(192, 168, 1, 1));

	if (DT_ETH0_INIT() == 0) {
		net_if_set_up(&eth_if);
		net_if_set_default(&eth_if);
		printk("[eastra] eth0 up\n");
	} else {
		printk("[eastra] eth0 init failed\n");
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
