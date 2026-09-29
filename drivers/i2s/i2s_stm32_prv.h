/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file
 * @brief STM32 I2S driver-private declarations
 */

#ifndef EAS_DRIVERS_I2S_STM32_PRV_H
#define EAS_DRIVERS_I2S_STM32_PRV_H

#include <eas/device.h>
#include <eas/drivers/i2s.h>

#ifdef __cplusplus
extern "C" {
#endif

/** One muxed signal pin (DT child: bank/pin/af). */
struct i2s_stm32_pin {
	const struct device *bank; /**< GPIO bank device            */
	uint8_t pin;               /**< Pin number                  */
	uint8_t af;                /**< Alternate function          */
};

/** Immutable hardware descriptor for one I2S instance. */
struct i2s_stm32_config {
	uintptr_t base;                   /**< SPI/I2S register block (SPI2 = 0x40003800) */
	uintptr_t ext_base;               /**< companion I2Sxext block (RX; 0 if none)    */
	const struct device *dma;         /**< DMA controller device (generation time)   */
	unsigned int tx_stream;           /**< DMA stream used for TX (stream index 0..7) */
	unsigned int tx_channel;          /**< DMA channel select (0..7)                  */
	unsigned int rx_stream;           /**< DMA stream for capture (0 = no capture)    */
	unsigned int rx_channel;          /**< DMA capture channel select (0..7)         */
	const struct i2s_stm32_pin *pins; /**< DT pin children, muxed at init  */
	uint8_t num_pins;                 /**< their count                      */
};

/** Driver ops table; instances reference it from device.api. */
extern const struct i2s_driver_ops i2s_stm32_driver_ops;

/** Uniform device.init hook: opens the RCC gate, muxes the DT pin
 *  children, validates config, leaves the peripheral disabled. */
int i2s_stm32_device_init(struct device *dev);

/**
 * @brief Declare one I2S instance.
 */
#define I2S_STM32_DEVICE_DEFINE(node, dev_name, ...)                     \
	static const struct i2s_stm32_config node##_cfg = {__VA_ARGS__}; \
	struct device node = {                                           \
		.name = (dev_name),                                      \
		.api = &i2s_stm32_driver_ops,                            \
		.config = &node##_cfg,                                   \
		.data = NULL,                                            \
		.init = i2s_stm32_device_init,                           \
	}

#ifdef __cplusplus
}
#endif

#endif /* EAS_DRIVERS_I2S_STM32_PRV_H */
