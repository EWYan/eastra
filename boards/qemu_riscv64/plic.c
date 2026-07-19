/*
 * Copyright (c) 2026 eastra contributors
 */

/**
 * @file
 * @brief QEMU virt PLIC driver
 *
 * Minimal machine-mode PLIC support: per-source priority, per-hart
 * enable bits, and claim/complete.  Handlers are dispatched from
 * plic_dispatch() which is called by the trap handler on an external
 * interrupt (mcause == IRQ_M_EXTERNAL).
 */

#include "include/plic.h"
#include "include/sys_io.h"
#include "include/riscv_csr.h"

#include <stddef.h>

static struct plic_irq_slot g_slots[QEMU_RISCV_PLIC_IRQ_NUM];

void plic_init(void)
{
    unsigned long hart = r_mhartid();

    /* Disable and zero-prioritize all sources. */
    for (uint32_t i = 0; i < QEMU_RISCV_PLIC_IRQ_NUM; i++) {
        sys_write32(PLIC_PRIORITY(hart) + 4 * i, 0);
    }
    for (uint32_t i = 0; i < (QEMU_RISCV_PLIC_IRQ_NUM + 31) / 32; i++) {
        sys_write32(PLIC_MENABLE(hart) + 4 * i, 0);
    }
    sys_write32(PLIC_MTHRESHOLD(hart), 0);

    for (uint32_t i = 0; i < QEMU_RISCV_PLIC_IRQ_NUM; i++) {
        g_slots[i].handler = NULL;
        g_slots[i].arg = NULL;
    }
}

void plic_register_irq(uint32_t irq, eas_irq_handler_t handler, void *arg)
{
    if (irq >= QEMU_RISCV_PLIC_IRQ_NUM)
        return;
    g_slots[irq].handler = handler;
    g_slots[irq].arg = arg;
}

void plic_set_priority(uint32_t irq, uint32_t priority)
{
    if (irq >= QEMU_RISCV_PLIC_IRQ_NUM)
        return;
    if (priority > PLIC_MAX_PRIORITY)
        priority = PLIC_MAX_PRIORITY;
    /* Priority registers are global (not per-hart). */
    sys_write32(PLIC_PRIORITY(0) + 4 * irq, priority);
}

void plic_irq_enable(uint32_t irq)
{
    if (irq >= QEMU_RISCV_PLIC_IRQ_NUM)
        return;
    unsigned long hart = r_mhartid();
    uintptr_t en_reg = PLIC_MENABLE(hart) + 4 * (irq / 32);
    uint32_t bit = 1U << (irq % 32);
    sys_write32(en_reg, sys_read32(en_reg) | bit);
}

void plic_irq_disable(uint32_t irq)
{
    if (irq >= QEMU_RISCV_PLIC_IRQ_NUM)
        return;
    unsigned long hart = r_mhartid();
    uintptr_t en_reg = PLIC_MENABLE(hart) + 4 * (irq / 32);
    uint32_t bit = 1U << (irq % 32);
    sys_write32(en_reg, sys_read32(en_reg) & ~bit);
}

uint32_t plic_claim(void)
{
    unsigned long hart = r_mhartid();
    return sys_read32(PLIC_MCLAIM(hart));
}

void plic_complete(uint32_t irq)
{
    unsigned long hart = r_mhartid();
    sys_write32(PLIC_MCLAIM(hart), irq);
}

void plic_dispatch(void)
{
    uint32_t irq;
    while ((irq = plic_claim()) != 0) {
        if (irq < QEMU_RISCV_PLIC_IRQ_NUM && g_slots[irq].handler != NULL)
            g_slots[irq].handler(g_slots[irq].arg);
        plic_complete(irq);
    }
}
