/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief STM32 SDIO driver-private declarations
 */

#ifndef EAS_DRIVERS_SDIO_STM32_PRV_H
#define EAS_DRIVERS_SDIO_STM32_PRV_H

#include <stdint.h>

#include <eas/device.h>
#include <eas/drivers/sdio.h>

#ifdef __cplusplus
extern "C" {
#endif

/** One bus signal: the pin it leaves the chip on. */
struct sdio_stm32_pin {
	const struct device *bank; /**< GPIO bank device (a DT_GPIO*)  */
	uint8_t pin;               /**< pin number within the bank     */
	uint8_t af;                /**< alternate function (12)        */
};

/** Immutable per-instance descriptor. */
struct sdio_stm32_config {
	uintptr_t base;    /**< SDIO block base (0x40012c00)     */
	uint32_t clock_hz; /**< SDIOCLK fed to the divider (the
			    *   48 MHz PLLQ output)             */
	const struct sdio_stm32_pin *pins;
	uint8_t num_pins;
};

/** Runtime state: the card protocol context owned by sd_card.c. */
struct sdio_stm32_data {
	struct sd_card card;
};

/** Driver ops table; instances reference it from device.api. */
extern const struct sdio_driver_ops sdio_stm32_driver_ops;

/** Uniform device.init hook: register defaults (card clock
 *  divided for identification, interrupts masked, interface
 *  unpowered).  The RCC APB2 gate lives in the board's clock
 *  bring-up. */
int sdio_stm32_device_init(struct device *dev);

/**
 * @brief Declare one STM32 SDIO instance.
 */
#define SDIO_STM32_DEVICE_DEFINE(node, dev_name, ...)                     \
	static const struct sdio_stm32_config node##_cfg = {__VA_ARGS__}; \
	static struct sdio_stm32_data node##_data;                        \
	struct device node = {                                            \
		.name = (dev_name),                                       \
		.api = &sdio_stm32_driver_ops,                            \
		.config = &node##_cfg,                                    \
		.data = &node##_data,                                     \
		.init = sdio_stm32_device_init,                           \
	}

#ifdef __cplusplus
}
#endif

#endif /* EAS_DRIVERS_SDIO_STM32_PRV_H */
