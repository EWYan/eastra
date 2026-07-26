/*
 * Copyright (c) 2026 eastra contributors
 */

/**
 * @file
 * @brief QEMU virt board initialization
 *
 * Called from boot.S after BSS is cleared and the boot stack is set up.
 * Initializes the console, PLIC, and kernel heap, then calls
 * eas_kernel_init() so the clock subsystem registers its tick handler
 * before the timer hardware is enabled.  Finally enables machine
 * interrupts so the periodic tick starts flowing.
 */

#include <eas/config.h>
#include "include/board.h"
#include "include/memlayout.h"
#include "include/clint.h"
#include "include/plic.h"
#include "include/riscv_csr.h"
#include "include/riscv_encoding.h"

#include <eas/console.h>
#include <eas/drivers/uart_16550.h>
#include <eas/heap.h>
#include <eas/arch.h>
#include "../../../lib/heap/heap_internal.h"
#include "../../../kernel/include/kthread.h"

static struct eas_heap g_kernel_heap;

void qemu_system_init(void)
{
    const struct device *uart_dev;

    (void)uart_16550_init(&uart_dev);
    arch_putchar('\n');
    for (const char *p = "[eastra] qemu_riscv64 boot\n"; *p; p++)
        arch_putchar(*p);

    plic_init();

    /* Kernel heap over the RAM region carved out by the linker script. */
    eas_heap_init(&g_kernel_heap);
    eas_heap_add_region(&g_kernel_heap, __heap_start__,
                        (size_t)(__heap_end__ - __heap_start__));

    console_init(uart_dev);
    uart_16550_irq_register(uart_dev);

    /* Initialize the kernel: scheduler, clock (registers tick handler
     * with the kernel IRQ table), etc.  Must happen before we enable
     * the timer interrupt so the handler is in place. */
    eas_kernel_init();

    /* Program the first timer deadline and enable the timer + external
     * interrupt sources. */
    clint_timer_schedule(CLINT_TIMER_INTERVAL);
    clint_timer_enable();
    RISCV_CSR_SET(mie, MIE_MEIE);
    RISCV_CSR_SET(mstatus, MSTATUS_MIE);
}
