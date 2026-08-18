/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief QEMU virt board initialization (RV32)
 *
 * Called from head.S after BSS is cleared and the boot stack is set up.
 * Initializes the console, PLIC, and kernel heap, then calls
 * eas_kernel_init() -- which registers the clock tick handler and arms
 * the hardware timer.  Interrupts are left disabled here; the first
 * mret into the initial thread sets mstatus.MIE (via MPIE in the
 * thread's initial frame) so the tick starts flowing once the
 * scheduler runs.
 */

#include <eas/config.h>
#include "board.h"
#include "plic.h"

#include <eas/console.h>
#include <eas/drivers/uart.h>
#include <eas/mm.h>
#include <eas/arch.h>
#include <eas/kernel.h>

#include <generated/dt_devices.h>

void eas_board_init(void)
{
    /* Initialize the PLIC first so device init hooks can register
     * their ISRs. */
    plic_init();

    /* Bring up the console UART (instance from board.dts; the
     * generated macros are named by node label/alias, not driver, so
     * swapping the chip keeps this code valid). */
    DT_ALIAS_serial0_INIT();

    uart_console_set(&DT_CONSOLE);
    arch_putc('\n');
    for (const char *p = "[eastra] qemu_riscv32 boot\n"; *p; p++)
        arch_putc(*p);

    /* Kernel heap over the RAM region carved out by the linker script. */
    eas_malloc_init(__heap_start__, (size_t)(__heap_end__ - __heap_start__));

    console_init(&DT_CONSOLE);

    /* Initialize the kernel: scheduler, clock (registers tick handler
     * and arms the hardware timer), etc. */
    eas_kernel_init();
}
