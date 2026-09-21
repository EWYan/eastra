/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file
 * @brief Digital-to-analog converter driver API
 *
 * A synchronous DAC interface blending Zephyr's
 * dac_channel_setup()/dac_write_value() with this kernel's
 * millivolt convenience (the sibling of adc_read_mv()).  Channels
 * are the hardware's own channel numbers (1-based on the STM32); a
 * driver instance declares the channels a board wires up (and
 * their output pins) in the devicetree, configures the pins at
 * init, and serves blocking writes:
 *
 *   - @ref dac_setup() select a channel's resolution and enable it
 *   - @ref dac_write() one raw write, scaled to the resolution
 *     chosen at setup
 *   - @ref dac_write_mv() one write scaled from millivolts against
 *     the reference voltage the instance declares in the
 *     devicetree
 *
 * NuttX's message/FIFO DAC interface (/dev/dacN, ao_send()) is the
 * asynchronous sibling of this API; a streaming variant can grow on
 * the i2s driver's callback pattern if a waveform generator needs
 * it.
 */

#ifndef EAS_DRIVERS_DAC_H
#define EAS_DRIVERS_DAC_H

#include <errno.h>
#include <stdint.h>

#include <eas/device.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Driver ops table.  All hooks return 0 or a negative errno.  A
 * write is accepted only on a wired channel that has been set up
 * (the resolution chosen there bounds the raw range).
 */
struct dac_driver_ops {
	/** @brief Select @p resolution (bits, driver-defined set --
	 *         8 or 12 on the STM32) for @p channel and enable
	 *         it. */
	int (*setup)(const struct device *dev, uint8_t channel, uint8_t resolution);

	/** @brief One raw write to @p channel (0 .. 2^resolution-1,
	 *         right-aligned). */
	int (*write)(const struct device *dev, uint8_t channel, uint32_t value);

	/** @brief One write to @p channel scaled from millivolts
	 *         against the instance's reference voltage; values
	 *         above the reference saturate. */
	int (*write_mv)(const struct device *dev, uint8_t channel, unsigned mv);
};

/** Fetch the DAC ops table attached to a device (NULL-safe). */
static inline const struct dac_driver_ops *dac_ops(const struct device *dev)
{
	return dev ? (const struct dac_driver_ops *)dev->api : NULL;
}

/**
 * @brief Select @p resolution for @p channel and enable it.
 *
 * Must precede any write on the channel.
 */
static inline int dac_setup(const struct device *dev, uint8_t channel, uint8_t resolution)
{
	const struct dac_driver_ops *ops = dac_ops(dev);

	if (ops == NULL || ops->setup == NULL)
		return -ENOSYS;
	return ops->setup(dev, channel, resolution);
}

/** @brief One raw write to @p channel. */
static inline int dac_write(const struct device *dev, uint8_t channel, uint32_t value)
{
	const struct dac_driver_ops *ops = dac_ops(dev);

	if (ops == NULL || ops->write == NULL)
		return -ENOSYS;
	return ops->write(dev, channel, value);
}

/** @brief One write to @p channel scaled from millivolts against
 *         the instance's reference voltage (saturating). */
static inline int dac_write_mv(const struct device *dev, uint8_t channel, unsigned mv)
{
	const struct dac_driver_ops *ops = dac_ops(dev);

	if (ops == NULL || ops->write_mv == NULL)
		return -ENOSYS;
	return ops->write_mv(dev, channel, mv);
}

#ifdef __cplusplus
}
#endif

#endif /* EAS_DRIVERS_DAC_H */
