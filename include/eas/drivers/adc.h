/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file
 * @brief Analog-to-digital converter driver API
 *
 * A synchronous, single-sample ADC interface in the style of
 * Zephyr's @c adc_channel_setup()/adc_read(), scaled down to this
 * kernel's device model (no DMA, no async sequences, no device-tree
 * phandle channels).  Channels are the hardware's own channel
 * numbers; a driver instance declares the channels a board wires up
 * (and their pins) in the devicetree, configures the pins at init,
 * and serves blocking one-shot reads:
 *
 *   - @ref adc_setup() apply any per-channel hardware configuration
 *   - @ref adc_read() one conversion, raw scaled result
 *   - @ref adc_read_avg() several conversions, averaged
 *   - @ref adc_read_mv() one conversion, scaled to millivolts
 *     against the reference voltage the instance declares in the
 *     devicetree
 *
 * Streams (DMA push into a queue, NuttX-style) are a possible future
 * extension; the i2s driver shows the callback pattern for it.
 */

#ifndef EAS_DRIVERS_ADC_H
#define EAS_DRIVERS_ADC_H

#include <errno.h>
#include <stdint.h>

#include <eas/device.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Driver ops table.  Reads return the raw or converted sample on
 * success (non-negative) or a negative errno.  Raw results are
 * full-scale positive integers whose range is the driver's
 * resolution (12 bits on the STM32: 0..4095).
 */
struct adc_driver_ops {
	/** @brief Apply per-channel hardware configuration. */
	int (*setup)(const struct device *dev, uint8_t channel);

	/** @brief One conversion on @p channel; @return the raw sample
	 *         or a negative errno. */
	int (*read)(const struct device *dev, uint8_t channel);

	/** @brief @p times conversions averaged (for a noisy input,
	 *         the software sibling of hardware oversampling). */
	int (*read_avg)(const struct device *dev, uint8_t channel, unsigned times);

	/** @brief One conversion scaled to millivolts against the
	 *         instance's reference voltage. */
	int (*read_mv)(const struct device *dev, uint8_t channel);
};

/** Fetch the ADC ops table attached to a device (NULL-safe). */
static inline const struct adc_driver_ops *adc_ops(const struct device *dev)
{
	return dev ? (const struct adc_driver_ops *)dev->api : NULL;
}

/**
 * @brief Apply per-channel hardware configuration.
 *
 * The STM32 driver reprograms the channel sequence per read anyway,
 * so this is only needed to validate a channel or apply a non-reset
 * configuration; the wrappers tolerate a missing hook with
 * @c -ENOSYS.
 */
static inline int adc_setup(const struct device *dev, uint8_t channel)
{
	const struct adc_driver_ops *ops = adc_ops(dev);

	if (ops == NULL || ops->setup == NULL)
		return -ENOSYS;
	return ops->setup(dev, channel);
}

/** @brief One conversion on @p channel.  @return the raw sample
 *         (0..full scale) or a negative errno. */
static inline int adc_read(const struct device *dev, uint8_t channel)
{
	const struct adc_driver_ops *ops = adc_ops(dev);

	if (ops == NULL || ops->read == NULL)
		return -ENOSYS;
	return ops->read(dev, channel);
}

/** @brief @p times conversions on @p channel, averaged.
 *         @return the average raw sample or a negative errno. */
static inline int adc_read_avg(const struct device *dev, uint8_t channel, unsigned times)
{
	const struct adc_driver_ops *ops = adc_ops(dev);

	if (ops == NULL || ops->read_avg == NULL)
		return -ENOSYS;
	return ops->read_avg(dev, channel, times);
}

/** @brief One conversion on @p channel, scaled to millivolts
 *         against the instance's reference voltage.
 *         @return millivolts or a negative errno. */
static inline int adc_read_mv(const struct device *dev, uint8_t channel)
{
	const struct adc_driver_ops *ops = adc_ops(dev);

	if (ops == NULL || ops->read_mv == NULL)
		return -ENOSYS;
	return ops->read_mv(dev, channel);
}

#ifdef __cplusplus
}
#endif

#endif /* EAS_DRIVERS_ADC_H */
