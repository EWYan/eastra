/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file
 * @brief Generic display (framebuffer-less panel) subsystem
 *
 * Panels here are write-only command-stream devices (MCU-interface
 * TFTs on a parallel bus): the API exposes window addressing plus a
 * raw pixel push, the shape LVGL's flush callback and every linear
 * blitter need.  A full-framebuffer API (readback, composition)
 * does not fit the hardware and is deliberately not modeled.
 *
 * Usage pattern (one frame area):
 *
 *   display_set_window(dev, x0, y0, x1, y1);
 *   display_write(dev, pixels, (x1 - x0 + 1) * (y1 - y0 + 1));
 *
 * Pixels are uint16_t RGB565, row-major inside the window.
 */

#ifndef EAS_DRIVERS_DISPLAY_H
#define EAS_DRIVERS_DISPLAY_H

#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <eas/device.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Geometry as the panel reports it (post-orientation). */
struct display_info {
	uint16_t width;  /**< Visible width in pixels.  */
	uint16_t height; /**< Visible height in pixels. */
};

/** Scan directions (read "A_B": A = X travel, B = Y travel).  The
 *  MADCTL MY/MX/MV mapping follows the panel conventions, and the
 *  MV bit picks the visible orientation: directions 4-7 swap the
 *  axes and give the landscape view of a native-portrait panel. */
enum display_scan_dir {
	DISPLAY_SCAN_L2R_U2D = 0,
	DISPLAY_SCAN_L2R_D2U = 1,
	DISPLAY_SCAN_R2L_U2D = 2,
	DISPLAY_SCAN_R2L_D2U = 3,
	DISPLAY_SCAN_U2D_L2R = 4,
	DISPLAY_SCAN_U2D_R2L = 5,
	DISPLAY_SCAN_D2U_L2R = 6,
	DISPLAY_SCAN_D2U_R2L = 7,
};

/**
 * Driver ops table for display devices.
 */
struct display_driver_ops {
	/** @brief Turn the panel (and backlight) on. */
	int (*on)(const struct device *dev);
	/** @brief Turn the panel (and backlight) off. */
	int (*off)(const struct device *dev);
	/** @brief Fill in the panel's visible geometry. */
	int (*get_info)(const struct device *dev, struct display_info *info);
	/** @brief Set the GRAM address window (inclusive corners);
	 *         the next write streams into it, row-major. */
	int (*set_window)(const struct device *dev, uint16_t x0, uint16_t y0, uint16_t x1,
			  uint16_t y1);
	/** @brief Stream @p count RGB565 pixels into the current window. */
	int (*write)(const struct device *dev, const uint16_t *pixels, size_t count);
};

/** Fetch the display ops table attached to a device (NULL-safe). */
static inline const struct display_driver_ops *display_ops(const struct device *dev)
{
	return dev ? (const struct display_driver_ops *)dev->api : NULL;
}

/** @brief Turn the panel on. */
static inline int display_on(const struct device *dev)
{
	const struct display_driver_ops *ops = display_ops(dev);

	if (ops == NULL || ops->on == NULL)
		return -ENOSYS;
	return ops->on(dev);
}

/** @brief Turn the panel off. */
static inline int display_off(const struct device *dev)
{
	const struct display_driver_ops *ops = display_ops(dev);

	if (ops == NULL || ops->off == NULL)
		return -ENOSYS;
	return ops->off(dev);
}

/** @brief Query the visible geometry. */
static inline int display_get_info(const struct device *dev, struct display_info *info)
{
	const struct display_driver_ops *ops = display_ops(dev);

	if (ops == NULL || ops->get_info == NULL || info == NULL)
		return -ENOSYS;
	return ops->get_info(dev, info);
}

/** @brief Set the GRAM address window (inclusive corners). */
static inline int display_set_window(const struct device *dev, uint16_t x0, uint16_t y0,
				     uint16_t x1, uint16_t y1)
{
	const struct display_driver_ops *ops = display_ops(dev);

	if (ops == NULL || ops->set_window == NULL)
		return -ENOSYS;
	return ops->set_window(dev, x0, y0, x1, y1);
}

/** @brief Stream @p count RGB565 pixels into the current window. */
static inline int display_write(const struct device *dev, const uint16_t *pixels, size_t count)
{
	const struct display_driver_ops *ops = display_ops(dev);

	if (ops == NULL || ops->write == NULL)
		return -ENOSYS;
	return ops->write(dev, pixels, count);
}

#ifdef __cplusplus
}
#endif

#endif /* EAS_DRIVERS_DISPLAY_H */
