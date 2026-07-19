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
#include "include/console.h"

#include <eas/thread.h>
#include <eas/clock.h>
#include <eas/arch.h>

#include "../../kernel/include/kthread.h"

static struct eas_thread g_demo_thread;
static struct eas_thread g_main_thread;
static char g_demo_stack[CONFIG_EAS_MAIN_STACK_SIZE];
static char g_main_stack[CONFIG_EAS_MAIN_STACK_SIZE];

static void demo_thread(void *arg)
{
    (void)arg;
    for (;;) {
        console_puts("hello from demo thread\n");
        eas_thread_yield();
    }
}

static void main_entry(void *arg)
{
    (void)arg;

    eas_thread_create(&g_demo_thread, "demo", 1,
                      g_demo_stack, sizeof(g_demo_stack),
                      demo_thread, NULL);

    eas_tick_t last = 0;
    for (;;) {
        eas_tick_t now = eas_tick_get();
        if (now != last) {
            console_puts("main: tick=");

            char buf[12];
            int i = 0;
            eas_tick_t t = now;
            if (t == 0) {
                buf[i++] = '0';
            } else {
                while (t > 0) {
                    buf[i++] = '0' + (t % 10);
                    t /= 10;
                }
            }
            while (i > 0)
                console_putc(buf[--i]);
            console_putc('\n');
            last = now;
        }
        eas_thread_yield();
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
