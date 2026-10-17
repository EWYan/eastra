/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file
 * @brief GT9xxx capacitive touchscreen driver-private declarations
 */

#ifndef EAS_DRIVERS_INPUT_GT9XXX_PRV_H
#define EAS_DRIVERS_INPUT_GT9XXX_PRV_H

#include <stdbool.h>
#include <stdint.h>

#include <eas/device.h>
#include <eas/drivers/gpio.h>
#include <eas/drivers/i2c.h>
#include <eas/input.h>
#include <eas/work.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Immutable descriptor for one GT9xxx touch instance. */
struct gt9xxx_config {
	const struct device *bus;      /**< I2C bus device (phandle)        */
	uint8_t addr;                  /**< 7-bit address (0x14 or 0x5d)    */
	const struct device *int_bank; /**< INT GPIO bank (phandle)        */
	unsigned int int_pin;
	const struct device *rst_bank; /**< RST GPIO bank (phandle)       */
	unsigned int rst_pin;
	uint16_t width;       /**< Visible width (post-mapping)    */
	uint16_t height;      /**< Visible height (post-mapping)   */
	uint8_t swap_axes;    /**< 1: panel axes rotated 90 deg    */
	uint8_t invert_x;     /**< 1: negate X after the swap      */
	uint16_t cal_x_scale; /**< Affine cal, x scale per-mille   */
	int16_t cal_x_offset; /**< Affine cal, x offset in px      */
	uint16_t cal_y_scale; /**< Affine cal, y scale per-mille   */
	int16_t cal_y_offset; /**< Affine cal, y offset in px      */
	unsigned int poll_ms; /**< Scan period                     */
};

/** Runtime state for one instance. */
struct gt9xxx_data {
	struct eas_dwork dwork;
	bool down;
	bool polling;
	bool contact;      /**< Latched contact state (frame-driven). */
	bool press_seen;   /**< One contact frame seen (stale-frame guard). */
	uint8_t bus_fails; /**< Consecutive failed status reads (watchdog). */
	uint16_t cur_x;    /**< Last reported position.               */
	uint16_t cur_y;
	uint16_t last_x;
	uint16_t last_y;
};

/** Driver ops table; instances reference it from device.api. */
extern const struct input_driver_ops gt9xxx_driver_ops;

/** Uniform device.init hook (late phase: the reset sleeps). */
int gt9xxx_device_init(struct device *dev);

/**
 * @brief Declare one GT9xxx touch instance.
 *
 * @param node  Symbol base; the @c struct device is named @p node.
 */
#define GT9XXX_DEVICE_DEFINE(node, dev_name, ...)                     \
	static const struct gt9xxx_config node##_cfg = {__VA_ARGS__}; \
	static struct gt9xxx_data node##_data;                        \
	struct device node = {                                        \
		.name = (dev_name),                                   \
		.api = &gt9xxx_driver_ops,                            \
		.config = &node##_cfg,                                \
		.data = &node##_data,                                 \
		.init = gt9xxx_device_init,                           \
	}

#ifdef __cplusplus
}
#endif

#endif /* EAS_DRIVERS_INPUT_GT9XXX_PRV_H */
