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
 * stack is up).  The ISR is wired via dev->irq_register(dev, iface)
 * once PLIC is initialized.
 */

#ifndef EAS_DRIVERS_E1000_H
#define EAS_DRIVERS_E1000_H

#include <eas/device.h>
#include <eas/net/net_if.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifdef __cplusplus
}
#endif

#endif /* EAS_DRIVERS_E1000_H */
