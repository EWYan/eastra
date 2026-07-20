/*
 * Copyright (c) 2026 eastra contributors
 */

/**
 * @file
 * @brief QEMU virt board main entry
 *
 * Called from boot.S after qemu_system_init().  Initializes the kernel,
 * creates a demo thread, and starts the scheduler.  The scheduler never
 * returns.
 */

#include <eas/config.h>
#include "include/board.h"
#include "include/uart.h"
#include <eas/sys/printk.h>

#include <eas/thread.h>
#include <eas/clock.h>
#include <eas/arch.h>

#include "../../kernel/include/kthread.h"

static struct eas_thread g_main_thread;
static char g_main_stack[CONFIG_EAS_MAIN_STACK_SIZE];
static struct eas_thread g_demo_thread;
static char g_demo_stack[CONFIG_EAS_MAIN_STACK_SIZE];

static void demo_entry(void *arg)
{
    (void)arg;

    for (;;) {
        printk("[demo] running...\n");
        eas_thread_sleep(500);
    }
}

static void main_entry(void *arg)
{
    (void)arg;

    printk("\n[eastra] main_entry...\n");

    eas_thread_create(&g_demo_thread, "demo", 10,
                      g_demo_stack, sizeof(g_demo_stack),
                      demo_entry, NULL);

    for (;;) {
        printk("[main] sleeping 1000ms...\n");
        eas_thread_sleep(1000);
        printk("[main] woke up\n");
    }
}

void qemu_main(void)
{
    /* eas_kernel_init() was already called from qemu_system_init() so
     * the clock tick handler is registered before the timer fires.
     * Here we just create the first threads and start the scheduler. */

    eas_thread_create(&g_main_thread, "main", 1,
                      g_main_stack, sizeof(g_main_stack),
                      main_entry, NULL);

    eas_kernel_start();

    /* Should never reach here. */
    for (;;)
        arch_cpu_idle();
}
