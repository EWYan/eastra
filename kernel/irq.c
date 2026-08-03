/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief Kernel IRQ dispatch table
 *
 * A flat array of handler+arg slots indexed by IRQ number.  The arch
 * trap entry calls eas_irq_dispatch(irq) for every interrupt; the
 * table routes it to the registered driver/subsystem handler.
 *
 * The table is not internally locked: on a single-hart cooperative
 * system, handler registration happens at init time (before interrupts
 * are enabled) and dispatch happens from the trap entry with interrupts
 * disabled by hardware.  When SMP or nested interrupts arrive this will
 * need a spinlock or per-cpu table.
 */

#include <eas/config.h>
#include <eas/irq.h>
#include <stddef.h>

struct eas_irq_slot {
    eas_irq_handler_t handler;
    void *arg;
};

static struct eas_irq_slot g_irq_table[EAS_NR_IRQS];

int eas_irq_register(int irq, eas_irq_handler_t handler, void *arg)
{
    if (irq < 0 || irq >= EAS_NR_IRQS)
        return -1;

    g_irq_table[irq].handler = handler;
    g_irq_table[irq].arg     = arg;
    return 0;
}

int eas_irq_detach(int irq)
{
    return eas_irq_register(irq, NULL, NULL);
}

void eas_irq_dispatch(int irq)
{
    if (irq < 0 || irq >= EAS_NR_IRQS)
        return;

    eas_irq_handler_t h = g_irq_table[irq].handler;
    if (h != NULL)
        h(irq, g_irq_table[irq].arg);
}

bool eas_irq_is_registered(int irq)
{
    if (irq < 0 || irq >= EAS_NR_IRQS)
        return false;
    return g_irq_table[irq].handler != NULL;
}
