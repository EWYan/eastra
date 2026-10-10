/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * Mynewt console shim for eastra: the handful of NimBLE files
 * that print through console_printf (e.g. the GATT local dump) end
 * up on printk.
 */

#ifndef EAS_BT_CONSOLE_SHIM_H
#define EAS_BT_CONSOLE_SHIM_H

#include <eas/sys/printk.h>

#ifdef __cplusplus
extern "C" {
#endif

#define console_printf(fmt, ...) printk(fmt, ##__VA_ARGS__)

#ifdef __cplusplus
}
#endif

#endif /* EAS_BT_CONSOLE_SHIM_H */
