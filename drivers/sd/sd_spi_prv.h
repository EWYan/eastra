/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief STM32 SDIO driver-private declarations
 */

#ifndef EAS_DRIVERS_SD_SPI_PRV_H
#define EAS_DRIVERS_SD_SPI_PRV_H

#include <stdint.h>

#include <eas/device.h>
#include <eas/sd/sd.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Immutable per-instance descriptor: the four bus signals. */
struct sd_spi_config {
	const struct device *clk_bank; /**< SCK pin bank   */
	uint8_t clk_pin;
	const struct device *mosi_bank; /**< CMD pin bank   */
	uint8_t mosi_pin;
	const struct device *miso_bank; /**< DAT0 pin bank  */
	uint8_t miso_pin;
	const struct device *cs_bank; /**< DAT3 pin bank  */
	uint8_t cs_pin;
};

/** Runtime state: bit timing. */
struct sd_spi_data {
	unsigned half_delay; /**< idle loops per half bit (0 = full
			      *   GPIO speed, ~2-4 MHz)             */
};

/** Driver ops table; instances reference it from device.api. */
extern const struct sd_host_ops sd_spi_host_ops;

/** Uniform device.init hook: the bit-timing default.  The pins
 *  are claimed per session in set_clock(). */
int sd_spi_device_init(struct device *dev);

/**
 * @brief Declare one bit-bang SPI-mode SD host instance.
 */
#define SD_SPI_DEVICE_DEFINE(node, dev_name, ...)                     \
	static const struct sd_spi_config node##_cfg = {__VA_ARGS__}; \
	static struct sd_spi_data node##_data;                        \
	struct device node = {                                        \
		.name = (dev_name),                                   \
		.api = &sd_spi_host_ops,                              \
		.config = &node##_cfg,                                \
		.data = &node##_data,                                 \
		.init = sd_spi_device_init,                           \
	}

#ifdef __cplusplus
}
#endif

#endif /* EAS_DRIVERS_SD_SPI_PRV_H */
