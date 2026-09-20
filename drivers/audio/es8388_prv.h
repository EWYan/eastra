/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file
 * @brief ES8388 audio codec driver-private declarations
 */

#ifndef EAS_DRIVERS_ES8388_PRV_H
#define EAS_DRIVERS_ES8388_PRV_H

#include <stddef.h>

#include <eas/device.h>
#include <eas/drivers/codec.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Immutable descriptor for one ES8388 instance. */
struct es8388_config {
	const struct device *bus; /**< I2C bus device (generation time:
				   *   the bus's label macro)          */
	uint8_t addr;             /**< 7-bit control address (0x10)      */
};

/** Runtime state (bus copied from the config at init). */
struct es8388_data {
	const struct device *bus;
};

/** One {register, value} write of the control-port init sequence. */
struct es8388_reg_write {
	uint8_t reg;
	uint8_t val;
};

/** Codec ops table implemented by this driver. */
extern const struct codec_driver_ops es8388_codec_ops;

/** Uniform device.init hook: validates the bus binding. */
int es8388_device_init(struct device *dev);

/**
 * @brief Declare one ES8388 instance.
 */
#define ES8388_DEVICE_DEFINE(node, dev_name, ...)                     \
	static const struct es8388_config node##_cfg = {__VA_ARGS__}; \
	static struct es8388_data node##_data;                        \
	struct device node = {                                        \
		.name = (dev_name),                                   \
		.api = &es8388_codec_ops,                             \
		.config = &node##_cfg,                                \
		.data = &node##_data,                                 \
		.init = es8388_device_init,                           \
	}

#ifdef __cplusplus
}
#endif

#endif /* EAS_DRIVERS_ES8388_PRV_H */
