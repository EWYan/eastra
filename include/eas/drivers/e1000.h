/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief Intel e1000 (QEMU virt) Ethernet driver public interface
 *
 * The board calls e1000_init() after the net stack (net_init()) is up;
 * it probes PCI, resets the device, registers a net_dev, and returns
 * its handle.  e1000_irq_register() wires the RX ISR into the kernel
 * IRQ table and unmask interrupts -- call it once PLIC is initialized.
 */

#ifndef EAS_DRIVERS_E1000_H
#define EAS_DRIVERS_E1000_H

#include <eas/net/net_dev.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Bring up the e1000 NIC and register it with the net stack.
 *
 * @return The registered net_dev handle, or NULL if the device was
 *         not found or initialization failed.
 */
struct net_dev *e1000_init(void);

/**
 * @brief Register the e1000 ISR with the kernel IRQ table.
 *
 * Must be called after plic_init() and after e1000_init().  Enables
 * and unmasks the device's RX interrupt.
 *
 * @param ndev Handle returned by e1000_init().
 */
void e1000_irq_register(struct net_dev *ndev);

#ifdef __cplusplus
}
#endif

#endif /* EAS_DRIVERS_E1000_H */
