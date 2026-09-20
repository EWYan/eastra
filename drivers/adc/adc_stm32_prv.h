/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief STM32 ADC driver-private declarations
 */

#ifndef EAS_DRIVERS_ADC_STM32_PRV_H
#define EAS_DRIVERS_ADC_STM32_PRV_H

#include <stdbool.h>
#include <stdint.h>

#include <eas/config.h>
#include <eas/device.h>
#include <eas/drivers/adc.h>

#ifdef __cplusplus
extern "C" {
#endif

/** One wired-up channel: the ADC channel number and the pin it
 *  arrives on (configured to analog at init). */
struct adc_stm32_channel {
	const struct device *bank; /**< GPIO bank device (generation
				    *   time: a DT_GPIO* label macro) */
	uint8_t pin;               /**< Pin number within the bank   */
	uint8_t channel;           /**< ADC channel number (0..18)   */
};

/** Immutable per-instance descriptor. */
struct adc_stm32_config {
	uintptr_t base;    /**< ADC block base (ADC1: 0x40012000) */
	uint16_t vref_mv;  /**< Analog reference for read_mv      */
	uint8_t clock_div; /**< ADC clock = PCLK2 / clock_div
			    *   (2, 4, 6 or 8)                   */
	const struct adc_stm32_channel *channels;
	uint8_t num_channels;
};

/** Driver ops table; instances reference it from device.api. */
extern const struct adc_driver_ops adc_stm32_driver_ops;

/** Uniform device.init hook: gate-independent bring-up -- pin
 *  configuration and ADC power-on (the RCC gate lives in the board's
 *  clock bring-up). */
int adc_stm32_device_init(struct device *dev);

/**
 * @brief Declare one STM32 ADC instance.
 */
#define ADC_STM32_DEVICE_DEFINE(node, dev_name, ...)                     \
	static const struct adc_stm32_config node##_cfg = {__VA_ARGS__}; \
	struct device node = {                                           \
		.name = (dev_name),                                      \
		.api = &adc_stm32_driver_ops,                            \
		.config = &node##_cfg,                                   \
		.data = NULL,                                            \
		.init = adc_stm32_device_init,                           \
	}

#ifdef __cplusplus
}
#endif

#endif /* EAS_DRIVERS_ADC_STM32_PRV_H */
