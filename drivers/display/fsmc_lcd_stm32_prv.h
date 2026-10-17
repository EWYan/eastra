/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file
 * @brief STM32 FSMC 8080-interface LCD driver-private declarations
 */

#ifndef EAS_DRIVERS_DISPLAY_FSMC_LCD_STM32_PRV_H
#define EAS_DRIVERS_DISPLAY_FSMC_LCD_STM32_PRV_H

#include <stddef.h>
#include <stdint.h>

#include <eas/device.h>
#include <eas/drivers/display.h>
#include <eas/drivers/gpio.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Immutable descriptor for one FSMC 8080 LCD instance. */
struct fsmc_lcd_config {
	uintptr_t base;               /**< CPU address of the bank window (NE base)  */
	unsigned int bank;            /**< FSMC NE bank (1..4)                        */
	unsigned int rs_bit;          /**< FSMC address line wired to the panel D/CX  */
	unsigned int addset;          /**< BWTR ADDSET: write address setup, HCLK     */
	unsigned int datast;          /**< BWTR DATAST: write data setup, HCLK         */
	unsigned int read_addset;     /**< BTR ADDSET (slow ID/GRAM reads)       */
	unsigned int read_datast;     /**< BTR DATAST                             */
	const struct device *bl_bank; /**< Backlight GPIO bank (phandle)      */
	unsigned int bl_pin;          /**< Backlight GPIO pin                  */
	uint16_t panel_width;         /**< Native (portrait) width, pixels          */
	uint16_t panel_height;        /**< Native (portrait) height, pixels         */
	uint8_t scan_dir;             /**< Initial scan direction (DISPLAY_SCAN_*)   */
};

/** Runtime state for one instance. */
struct fsmc_lcd_data {
	uint16_t id;         /**< Probed controller ID (0x5510, 0x9806, ...) */
	uint16_t width;      /**< Visible width after orientation            */
	uint16_t height;     /**< Visible height after orientation           */
	uintptr_t cmd_addr;  /**< Register/command latch address             */
	uintptr_t data_addr; /**< Data latch address                         */
};

/** Driver ops table; instances reference it from device.api. */
extern const struct display_driver_ops fsmc_lcd_driver_ops;

/** Uniform device.init hook (late phase: the bring-up sleeps). */
int fsmc_lcd_device_init(struct device *dev);

/**
 * @brief Declare one FSMC LCD instance.
 *
 * @param node  Symbol base; the @c struct device is named @p node.
 */
#define FSMC_LCD_DEVICE_DEFINE(node, dev_name, ...)                     \
	static const struct fsmc_lcd_config node##_cfg = {__VA_ARGS__}; \
	static struct fsmc_lcd_data node##_data;                        \
	struct device node = {                                          \
		.name = (dev_name),                                     \
		.api = &fsmc_lcd_driver_ops,                            \
		.config = &node##_cfg,                                  \
		.data = &node##_data,                                   \
		.init = fsmc_lcd_device_init,                           \
	}

#ifdef __cplusplus
}
#endif

#endif /* EAS_DRIVERS_DISPLAY_FSMC_LCD_STM32_PRV_H */
