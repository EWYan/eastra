/*
 * Copyright (c) 2026 eastra contributors
 */

/**
 * @file
 * @brief QEMU virt board initialization
 *
 * Called from boot.S after BSS is cleared and the boot stack is set up.
 * Initializes the console, PLIC, and CLINT timer, then enables machine
 * interrupts so the periodic tick starts flowing.
 */

#include "include/board.h"
#include "include/console.h"
#include "include/clint.h"
#include "include/plic.h"
#include "include/riscv_csr.h"
#include "include/riscv_encoding.h"

#include <eas/heap.h>
#include <eas/arch.h>
#include "../../../lib/heap/heap_internal.h"

static struct eas_heap g_kernel_heap;

void qemu_system_init(void)
{
    console_init();
    console_puts("\n[eastra] qemu_riscv64 boot\n");

    plic_init();
    clint_timer_schedule(QEMU_RISCV_TIMER_INTERVAL);

    /* Kernel heap over the RAM region carved out by the linker script. */
    eas_heap_init(&g_kernel_heap);
    eas_heap_add_region(&g_kernel_heap, __heap_start__,
                        (size_t)(__heap_end__ - __heap_start__));

    /* Enable machine timer + external interrupts. */
    clint_timer_enable();
    EAS_CSR_SET(mie, MIE_MEIE);
    EAS_CSR_SET(mstatus, MSTATUS_MIE);
}
