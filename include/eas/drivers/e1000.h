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
#include <eas/net/net_if.h>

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
 * @brief Register one instance's ISR with the kernel IRQ table and
 *        enable its PLIC source.
 *
 * Must be called after plic_init(), e1000_init(), and net_if_add().
 * The IRQ line comes from the instance config; the bound net_if is
 * the ISR argument, so received frames go straight to their
 * interface without a lookup.
 *
 * @param iface Interface bound to this instance via net_if_add().
 */
void e1000_irq_register(struct net_if *iface);

#ifdef __cplusplus
}
#endif

#endif /* EAS_DRIVERS_E1000_H */
