/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief Intel e1000 (QEMU virt) Ethernet driver public interface
 *
 * The board calls e1000_init() after the net stack (net_init()) is up;
 * it probes PCI, resets the device, registers a net_dev, and returns
 * the "eth0" struct device handle.  e1000_irq_register() wires the RX
 * ISR into the kernel IRQ table and unmasks interrupts -- call it once
 * PLIC is initialized.
 */

#ifndef EAS_DRIVERS_E1000_H
#define EAS_DRIVERS_E1000_H

#include <eas/device.h>
#include <eas/net/net_dev.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Bring up the e1000 NIC and register it with the net stack.
 *
 * @return The "eth0" struct device handle, or NULL if the device was
 *         not found or initialization failed.
 */
const struct device *e1000_init(void);

/**
 * @brief Fetch the net_dev registered by e1000_init().
 *
 * @param dev Handle returned by e1000_init().
 * @return The net_dev the stack routes through, or NULL if @p dev has
 *         not been initialized.
 */
struct net_dev *e1000_net_dev(const struct device *dev);

/**
 * @brief Register the e1000 ISR with the kernel IRQ table and enable
 *        its PLIC source.
 *
 * Must be called after plic_init() and after e1000_init().  The driver
 * binds its single static eth0 instance internally; no handle needs
 * to be passed in.
 */
void e1000_irq_register(void);

#ifdef __cplusplus
}
#endif

#endif /* EAS_DRIVERS_E1000_H */
