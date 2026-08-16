/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief QEMU virt board main entry
 *
 * Called from head.S after eas_board_init().  Creates the main
 * thread and starts the scheduler.  The scheduler never returns.
 */

#include <eas/config.h>
#include "eas/shell.h"
#include "board.h"
#include <eas/sys/printk.h>

#include <eas/thread.h>
#include <eas/clock.h>
#include <eas/arch.h>
#include <eas/kernel.h>

#include <eas/drivers/e1000.h>
#include <eas/net/ethernet.h>
#include <eas/net/net.h>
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
    /* Bring up the net stack first (net thread + protocol state),
     * then the NIC (its DT_INIT_e1000_BY_LABEL_eth0() macro is the
     * no-result form; we call the driver directly to check the
     * outcome), then the interface and its interrupt. */
    net_init();

    if (e1000_init(&DT_INST_BY_LABEL_eth0) != NULL) {
        static struct net_if e1000_if;
        net_if_add(&e1000_if, &DT_INST_BY_LABEL_eth0, NET_MAKE_IP(10, 0, 2, 15),
                   NET_MAKE_IP(255, 255, 255, 0), 0);
        net_if_set_up(&e1000_if);
        net_if_set_default(&e1000_if);
        e1000_irq_register(&e1000_if);
    }
#endif

    for (;;) {
        eas_thread_sleep(5000);
    }
}

void eas_board_main(void)
{
    /* eas_kernel_init() was already called from eas_board_init() so
     * the clock tick handler is registered before the timer fires.
     * Here we just create the first threads and start the scheduler. */

    eas_thread_create(&g_main_thread, "main", 20, g_main_stack, sizeof(g_main_stack), main_entry,
                      NULL);

    eas_kernel_start();

    /* Should never reach here. */
    for (;;)
        arch_cpu_idle();
}
