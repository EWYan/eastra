/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file
 * @brief STM32 FSMC NORSRAM driver-private declarations
 */

#ifndef EAS_DRIVERS_FSMC_SRAM_STM32_PRV_H
#define EAS_DRIVERS_FSMC_SRAM_STM32_PRV_H

#include <stddef.h>
#include <stdint.h>

#include <eas/device.h>
#include <eas/drivers/gpio.h>
#include <eas/drivers/sram.h>
#include <eas/drivers/stm32_mux.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Immutable hardware descriptor for one FSMC NORSRAM instance. */
struct fsmc_sram_config {
	uintptr_t base;                   /**< CPU address the bank window maps at    */
	size_t size;                      /**< Window size in bytes                   */
	unsigned int bank;                /**< FSMC NE bank (1..4)                    */
	unsigned int addset;              /**< BTR ADDSET: address setup, HCLK cycles */
	unsigned int datast;              /**< BTR DATAST: data setup, HCLK cycles    */
	const struct stm32_mux_pin *pins; /**< DT pin children (af = 12, fixed by
					   *   the template), muxed at init        */
	uint8_t num_pins;                 /**< their count                     */
};

/** Driver ops table; instances reference it from device.api. */
extern const struct sram_driver_ops fsmc_sram_driver_ops;

/** Uniform device.init hook: validates config, opens the RCC gate
 *  and muxes the DT pin children (AF12, pull-ups). */
int fsmc_sram_device_init(struct device *dev);

/**
 * @brief Declare one FSMC NORSRAM instance.
 */
#define FSMC_SRAM_DEVICE_DEFINE(node, dev_name, ...)                     \
	static const struct fsmc_sram_config node##_cfg = {__VA_ARGS__}; \
	struct device node = {                                           \
		.name = (dev_name),                                      \
		.api = &fsmc_sram_driver_ops,                            \
		.config = &node##_cfg,                                   \
		.data = NULL,                                            \
		.init = fsmc_sram_device_init,                           \
	}

#ifdef __cplusplus
}
#endif

#endif /* EAS_DRIVERS_FSMC_SRAM_STM32_PRV_H */
