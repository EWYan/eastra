/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief Intel e1000 (QEMU virt) Ethernet driver public interface
 *
 * Instances are declared in the device tree (ethernet nodes with
 * compatible "qemu,e1000") and generated into e1000_dt.c; the board
 * references them through the dt_devices.h macros (e.g.
 * DT_INST_BY_LABEL_eth0).  The board calls e1000_init() after the
 * net stack (net_init()) is up; it probes PCI, resets the device,
 * registers a net_dev, and returns the device handle.
 * e1000_irq_register() wires the RX ISR into the kernel IRQ table
 * and unmasks interrupts -- call it once PLIC is initialized.
 */

#ifndef EAS_DRIVERS_E1000_H
#define EAS_DRIVERS_E1000_H

#include <eas/device.h>
#include <eas/net/net_dev.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Bring up one e1000 instance and register it with the net stack.
 *
 * @param dev Device declared from the device tree (see e1000.dt.jinja2).
 * @return @p dev on success, NULL if the device was not found or
 *         initialization failed.
 */
const struct device *e1000_init(const struct device *dev);

/**
 * @brief Fetch the net_dev registered by e1000_init().
 *
 * @param dev Device declared from the device tree.
 * @return The net_dev the stack routes through, or NULL if @p dev has
 *         not been initialized.
 */
struct net_dev *e1000_net_dev(const struct device *dev);

/**
 * @brief Register one instance's ISR with the kernel IRQ table and
 *        enable its PLIC source.
 *
 * Must be called after plic_init() and after e1000_init().  The IRQ
 * line is taken from the instance config, so each declared NIC
 * registers its own handler.
 *
 * @param dev Device declared from the device tree.
 */
void e1000_irq_register(const struct device *dev);

#ifdef __cplusplus
}
#endif

#endif /* EAS_DRIVERS_E1000_H */
