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
 * DT_INST_NODE_eth0).  The device is brought up through its
 * device.init hook (called via DT_INIT_NODE_eth0() after the net
 * stack is up).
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
 * @brief Register one instance's ISR with the kernel IRQ table and
 *        enable its PLIC source.
 *
 * Must be called after plic_init(), the device init hook, and
 * net_if_add().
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
