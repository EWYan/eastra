/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file
 * @brief LVGL port API
 *
 * Exported through eas_lvgl's PUBLIC include path (the same one
 * that carries lv_conf.h to consumers), next to the port
 * implementation in subsys/lvgl/.
 */

#ifndef EAS_LVGL_PORT_H
#define EAS_LVGL_PORT_H

#include <stdbool.h>

#include <eas/device.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief UI entry point: build the widget tree on the active
 *        screen, called once from the LVGL thread before its
 *        lv_timer_handler() loop starts.
 */
typedef void (*lvgl_ui_fn)(void);

/**
 * @brief Bring up LVGL on a display (and optionally a touch input)
 *        in its own thread.
 *
 * Wires the kernel pieces LVGL needs: lv_malloc_core over a
 * private TLSF arena in the external FSMC SRAM, the tick/delay
 * callbacks over eas_tick/eas_sleep, a partial-mode draw buffer
 * in the external SRAM, and the display flush + pointer indev
 * over the display/input APIs.  The thread then runs @p ui once
 * and services lv_timer_handler() forever (CONFIG_LVGL_REFRESH_SLEEP_MS
 * per pass).
 *
 * Touch events arrive through the input event bus (the listener
 * runs in the touch driver's workqueue context) into a small
 * port-owned state the indev read callback copies under interrupt
 * masking -- no LVGL API is touched from the reporting context.
 *
 * @param display Display device (required, e.g. DT_LCD).
 * @param touch  Touch input device, NULL for a pointer-less panel.
 * @param ui     Widget-tree builder, NULL for an empty screen.
 *
 * @return 0, or a negative errno.
 */
int lvgl_port_start(const struct device *display, const struct device *touch, lvgl_ui_fn ui);

/**
 * @brief Whether the port thread is already running.
 *
 * Guards callers (shell restart commands) that would otherwise
 * re-initialize the display hardware behind the live UI and leave
 * ghosting.
 */
bool lvgl_port_running(void);

#ifdef __cplusplus
}
#endif

#endif /* EAS_LVGL_PORT_H */
